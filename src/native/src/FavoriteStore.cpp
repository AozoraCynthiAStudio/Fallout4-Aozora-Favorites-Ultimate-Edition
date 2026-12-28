#include "Aozora/FusionIcons.h"
#include "Aozora/FavoriteStore.h"
#include "Aozora/Workshop.h"
#include "Aozora/Selection.h"
#include "Aozora/Archive.h"
#include "Aozora/ConsumptionWindow.h"
#include <unordered_set>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <intrin.h>
#include <mutex>
#include <optional>
#include <regex>
#include <string_view>
#include <thread>
#include <unordered_map>

#include "F4SE/F4SE.h"
#include "RE/A/ActorEquipManager.h"
#include "RE/B/BGSInventoryInterface.h"
#include "RE/B/BGSInventoryList.h"
#include "RE/B/BGSObjectInstance.h"
#include "RE/B/BGSKeywordForm.h"
#include "RE/B/BGSObjectInstanceExtra.h"
#include "RE/E/ExtraUniqueID.h"
#include "RE/F/FavoritesManager.h"
#include "RE/Fallout.h"
#include "RE/T/TESDataHandler.h"
#include "RE/T/TESFile.h"
#include "RE/S/SendHUDMessage.h"
#include "RE/E/EquippedItem.h"
#include "RE/M/MiddleHighProcessData.h"
#include "RE/I/InventoryInterface.h"
#include "RE/P/PipboyMenu.h"
#include "RE/U/UI.h"
#include "RE/U/UIMessageQueue.h"
#include "RE/U/UI_MESSAGE_TYPE.h"
#include "RE/U/UIUtils.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "Aozora/ScaleformMenu.h"
#include "Aozora/Settings.h"

namespace Aozora::SWF
{
    namespace
    {
        constexpr std::uint32_t QUICKKEY_NONE = 0xFFFFFFFFu;
        constexpr std::uint32_t FAVORITES_RECORD = 'AF12';
        constexpr std::uint32_t GROUP_RECORD = 'AG13';
        // Opt in only after an explicit grouped selection. Test 12 singletons stay strict.
        std::unordered_set<std::uint32_t> groupedIDs;
        using DrinkPotion_t = bool (*)(RE::Actor*, RE::AlchemyItem*, std::uint32_t);

        struct Identity
        {
            std::uint32_t formID{ 0 };
            std::uint64_t instanceKey{ 0 };

            friend bool operator==(const Identity& a_lhs, const Identity& a_rhs) noexcept
            {
                return a_lhs.formID == a_rhs.formID && a_lhs.instanceKey == a_rhs.instanceKey;
            }
        };

        struct IdentityHash
        {
            std::size_t operator()(const Identity& a_identity) const noexcept
            {
                auto value = a_identity.instanceKey ^
                    (static_cast<std::uint64_t>(a_identity.formID) + 0x9E3779B97F4A7C15ull +
                        (a_identity.instanceKey << 6) + (a_identity.instanceKey >> 2));
                value ^= value >> 30;
                value *= 0xBF58476D1CE4E5B9ull;
                value ^= value >> 27;
                value *= 0x94D049BB133111EBull;
                value ^= value >> 31;
                return static_cast<std::size_t>(value);
            }
        };

        using StoredFavorite = Archive::Row;

        struct FISIconRule
        {
            std::string keyword;
            std::string iconLibrary;
            std::string iconClass;
        };

        struct AutoTagRule
        {
            std::string section;
            std::string pattern;
            std::string tag;
            bool wildcard{ false };
            std::optional<std::regex> expression;
        };

        void Log(std::string_view a_message);

        std::vector<FISIconRule> g_fisIconRules;
        bool g_fisIconRulesLoaded{ false };
        std::vector<AutoTagRule> g_autoTagRules;
        bool g_autoTagRulesLoaded{ false };
        std::size_t g_autoTagFileCount{ 0 };

        std::string TrimAscii(std::string value)
        {
            const auto isSpace = [](unsigned char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; };
            while (!value.empty() && isSpace(static_cast<unsigned char>(value.front()))) {
                value.erase(value.begin());
            }
            while (!value.empty() && isSpace(static_cast<unsigned char>(value.back()))) {
                value.pop_back();
            }
            return value;
        }

        std::string LowerAscii(std::string value)
        {
            for (auto& ch : value) {
                if (ch >= 'A' && ch <= 'Z') {
                    ch = static_cast<char>(ch - 'A' + 'a');
                }
            }
            return value;
        }

        std::optional<std::string> XmlAttribute(std::string_view element, std::string_view name)
        {
            std::size_t search = 0;
            while ((search = element.find(name, search)) != std::string_view::npos) {
                const auto before = search == 0 ? '\0' : element[search - 1];
                const auto after = search + name.size() < element.size() ? element[search + name.size()] : '\0';
                const auto identifier = [](char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
                };
                if (identifier(before) || identifier(after)) {
                    search += name.size();
                    continue;
                }
                auto cursor = search + name.size();
                while (cursor < element.size() &&
                    (element[cursor] == ' ' || element[cursor] == '\t' || element[cursor] == '\r' || element[cursor] == '\n')) {
                    ++cursor;
                }
                if (cursor >= element.size() || element[cursor] != '=') {
                    search += name.size();
                    continue;
                }
                ++cursor;
                while (cursor < element.size() &&
                    (element[cursor] == ' ' || element[cursor] == '\t' || element[cursor] == '\r' || element[cursor] == '\n')) {
                    ++cursor;
                }
                if (cursor >= element.size() || (element[cursor] != '\'' && element[cursor] != '"')) {
                    return std::nullopt;
                }
                const auto quote = element[cursor++];
                const auto end = element.find(quote, cursor);
                if (end == std::string_view::npos) {
                    return std::nullopt;
                }
                return std::string(element.substr(cursor, end - cursor));
            }
            return std::nullopt;
        }

        bool IsXmlTagStart(std::string_view text, std::size_t position, std::string_view tagName)
        {
            if (position == std::string_view::npos || text.compare(position, tagName.size(), tagName) != 0) {
                return false;
            }
            const auto after = position + tagName.size();
            return after >= text.size() || text[after] == ' ' || text[after] == '\t' ||
                text[after] == '\r' || text[after] == '\n' || text[after] == '>' || text[after] == '/';
        }

        std::size_t ParseFISXml(const std::filesystem::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            if (!file.is_open()) {
                return 0;
            }
            const std::string xml((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            std::size_t ruleCount = 0;
            std::size_t cursor = 0;
            while ((cursor = xml.find("<tags", cursor)) != std::string::npos) {
                if (!IsXmlTagStart(xml, cursor, "<tags")) {
                    cursor += 5;
                    continue;
                }
                const auto openEnd = xml.find('>', cursor);
                if (openEnd == std::string::npos) {
                    break;
                }
                const auto close = xml.find("</tags>", openEnd + 1);
                if (close == std::string::npos) {
                    break;
                }
                const auto library = XmlAttribute(std::string_view(xml).substr(cursor, openEnd - cursor + 1), "iconLibraryFile");
                // The FIS file contains a documentation comment with a
                // literal <tags> example before the real tag block. If this
                // block has no icon library, keep scanning instead of jumping
                // over the real block at the comment's closing </tags>.
                if (!library || library->empty()) {
                    cursor = openEnd + 1;
                    continue;
                }
                std::size_t tagCursor = openEnd + 1;
                while ((tagCursor = xml.find("<tag", tagCursor)) != std::string::npos && tagCursor < close) {
                    if (!IsXmlTagStart(xml, tagCursor, "<tag")) {
                        tagCursor += 4;
                        continue;
                    }
                    const auto tagEnd = xml.find('>', tagCursor);
                    if (tagEnd == std::string::npos || tagEnd >= close) {
                        break;
                    }
                    const auto element = std::string_view(xml).substr(tagCursor, tagEnd - tagCursor + 1);
                    const auto keyword = XmlAttribute(element, "keyword");
                    const auto icon = XmlAttribute(element, "icon");
                    if (keyword && icon && !keyword->empty() && !icon->empty()) {
                        g_fisIconRules.push_back({ TrimAscii(*keyword), TrimAscii(*library), TrimAscii(*icon) });
                        ++ruleCount;
                    }
                    tagCursor = tagEnd + 1;
                }
                cursor = close + 7;
            }
            return ruleCount;
        }

        void LoadFISIconRules()
        {
            if (g_fisIconRulesLoaded) {
                return;
            }
            g_fisIconRulesLoaded = true;
            g_fisIconRules.clear();

            const std::vector<std::filesystem::path> baseCandidates{
                "Data/Interface/ItemSorter/FIS (FallUI Item Sorter).xml",
                "Data/Interface/ItemSorter/FIS/FIS (FallUI Item Sorter).xml",
                "Interface/ItemSorter/FIS (FallUI Item Sorter).xml",
                "Interface/ItemSorter/FIS/FIS (FallUI Item Sorter).xml"
            };
            std::filesystem::path basePath;
            std::size_t baseRules = 0;
            std::error_code baseError;
            for (const auto& candidate : baseCandidates) {
                if (std::filesystem::is_regular_file(candidate, baseError)) {
                    basePath = candidate;
                    baseRules = ParseFISXml(basePath);
                    break;
                }
            }
            std::size_t addonRules = 0;
            std::size_t addonFiles = 0;
            const std::filesystem::path addonPath{ "Data/Interface/ItemSorter/FIS/TagConfiguration.Addons" };
            std::error_code error;
            if (std::filesystem::exists(addonPath, error) && std::filesystem::is_directory(addonPath, error)) {
                std::vector<std::filesystem::path> files;
                for (const auto& entry : std::filesystem::directory_iterator(addonPath, error)) {
                    if (error || !entry.is_regular_file(error)) {
                        continue;
                    }
                    const auto extension = LowerAscii(entry.path().extension().string());
                    if (extension == ".xml") {
                        files.push_back(entry.path());
                    }
                }
                std::sort(files.begin(), files.end());
                for (const auto& file : files) {
                    addonRules += ParseFISXml(file);
                    ++addonFiles;
                }
            }
            Log("FIS_CONFIG loaded=" + std::to_string(baseRules > 0 ? 1 : 0) +
                " basePath=" + (basePath.empty() ? "none" : basePath.string()) +
                " baseRules=" + std::to_string(baseRules) +
                " addonFiles=" + std::to_string(addonFiles) +
                " addonRules=" + std::to_string(addonRules) +
                " totalRules=" + std::to_string(g_fisIconRules.size()));
        }

        std::size_t ParseAutoTagsIni(const std::filesystem::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            if (!file.is_open()) {
                return 0;
            }
            std::string section;
            std::size_t ruleCount = 0;
            std::string line;
            while (std::getline(file, line)) {
                if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
                    line.erase(0, 3);
                }
                line = TrimAscii(std::move(line));
                if (line.empty() || line.front() == ';' || line.front() == '#') {
                    continue;
                }
                if (line.front() == '[' && line.back() == ']') {
                    section = LowerAscii(TrimAscii(line.substr(1, line.size() - 2)));
                    continue;
                }
                const auto separator = line.find('=');
                if (section.empty() || separator == std::string::npos) {
                    continue;
                }
                const auto pattern = TrimAscii(line.substr(0, separator));
                const auto value = TrimAscii(line.substr(separator + 1));
                const auto tagStart = value.find('[');
                const auto tagEnd = tagStart == std::string::npos ? std::string::npos : value.find(']', tagStart + 1);
                if (pattern.empty() || tagStart == std::string::npos || tagEnd <= tagStart + 1) {
                    continue;
                }
                AutoTagRule rule;
                rule.section = section;
                rule.pattern = pattern;
                rule.tag = TrimAscii(value.substr(tagStart + 1, tagEnd - tagStart - 1));
                rule.wildcard = pattern == "*";
                if (!rule.wildcard) {
                    try {
                        rule.expression.emplace(rule.pattern, std::regex::icase);
                    } catch (const std::regex_error&) {
                        continue;
                    }
                }
                g_autoTagRules.push_back(std::move(rule));
                ++ruleCount;
            }
            return ruleCount;
        }

        void LoadAutoTagRules()
        {
            if (g_autoTagRulesLoaded) {
                return;
            }
            g_autoTagRulesLoaded = true;
            g_autoTagRules.clear();
            const std::vector<std::filesystem::path> candidates{
                "Data/Interface/ItemSorter/FIS/AutoTags/AutoTags_en.ini",
                "Data/Interface/ItemSorter/FIS/AutoTags/AutoTags_cn.ini",
                "Interface/ItemSorter/FIS/AutoTags/AutoTags_en.ini",
                "Interface/ItemSorter/FIS/AutoTags/AutoTags_cn.ini"
            };
            std::size_t totalRules = 0;
            std::error_code error;
            for (const auto& candidate : candidates) {
                if (std::filesystem::is_regular_file(candidate, error)) {
                    totalRules += ParseAutoTagsIni(candidate);
                    ++g_autoTagFileCount;
                }
            }
            Log("FIS_AUTOTAGS files=" + std::to_string(g_autoTagFileCount) +
                " rules=" + std::to_string(totalRules));
        }

        std::pair<std::string, std::string> FISIconForTag(std::string_view tag)
        {
            LoadFISIconRules();
            for (auto rule = g_fisIconRules.rbegin(); rule != g_fisIconRules.rend(); ++rule) {
                if (rule->keyword == tag) {
                    return { rule->iconLibrary, rule->iconClass };
                }
            }
            return {};
        }

        std::string AutoTagSectionForObject(RE::TESBoundObject* object)
        {
            if (!object) {
                return {};
            }
            switch (object->GetFormType()) {
            case RE::ENUM_FORM_ID::kWEAP: return "weap";
            case RE::ENUM_FORM_ID::kARMO: return "armo";
            case RE::ENUM_FORM_ID::kALCH: return "alch";
            case RE::ENUM_FORM_ID::kAMMO: return "ammo";
            case RE::ENUM_FORM_ID::kMISC: return "misc";
            case RE::ENUM_FORM_ID::kNOTE: return "note";
            case RE::ENUM_FORM_ID::kBOOK: return "book";
            case RE::ENUM_FORM_ID::kOMOD: return "omod";
            case RE::ENUM_FORM_ID::kCMPO: return "cmpo";
            case RE::ENUM_FORM_ID::kINGR: return "ingr";
            case RE::ENUM_FORM_ID::kKEYM: return "keym";
            default: return {};
            }
        }

        std::pair<std::string, std::string> FISIconForAutoTag(std::string_view name,
            std::string_view section)
        {
            LoadAutoTagRules();
            const auto matches = [&](const AutoTagRule& rule) {
                if (rule.section != section || rule.wildcard || !rule.expression) {
                    return false;
                }
                return std::regex_search(name.begin(), name.end(), *rule.expression);
            };
            for (const auto& rule : g_autoTagRules) {
                if (matches(rule)) {
                    const auto icon = FISIconForTag(rule.tag);
                    if (!icon.second.empty()) {
                        return icon;
                    }
                }
            }
            for (const auto& rule : g_autoTagRules) {
                if (rule.section == section && rule.wildcard) {
                    const auto icon = FISIconForTag(rule.tag);
                    if (!icon.second.empty()) {
                        return icon;
                    }
                }
            }
            return {};
        }

        std::pair<std::string, std::string> FISIconForObject(RE::TESBoundObject* object)
        {
            LoadFISIconRules();
            if (!object) {
                return {};
            }
            const auto* keywordForm = object->As<RE::BGSKeywordForm>();
            if (!keywordForm) {
                return {};
            }
            // Later and more specific FIS rules override the base rule.
            for (auto rule = g_fisIconRules.rbegin(); rule != g_fisIconRules.rend(); ++rule) {
                if (keywordForm->HasKeywordString(rule->keyword)) {
                    return { rule->iconLibrary, rule->iconClass };
                }
            }
            return {};
        }

        std::pair<std::string, std::string> FISIconForName(std::string_view name)
        {
            LoadFISIconRules();
            std::size_t start = 0;
            while (start < name.size() &&
                (name[start] == ' ' || name[start] == '\t' || name[start] == '\r' || name[start] == '\n')) {
                ++start;
            }
            if (start >= name.size() || std::string_view("|{[(").find(name[start]) == std::string_view::npos) {
                return {};
            }
            const auto end = name.find_first_of("|}])", start + 1);
            if (end == std::string_view::npos || end <= start + 1) {
                return {};
            }
            const auto tag = TrimAscii(std::string(name.substr(start + 1, end - start - 1)));
            for (auto rule = g_fisIconRules.rbegin(); rule != g_fisIconRules.rend(); ++rule) {
                if (rule->keyword == tag) {
                    return { rule->iconLibrary, rule->iconClass };
                }
            }
            return {};
        }

        struct InventoryRef
        {
            RE::BGSInventoryItem* item{ nullptr };
            RE::BGSInventoryItem::Stack* stack{ nullptr };
            std::uint32_t stackID{ 0 };
            std::uint32_t total{ 0 };
        };

        std::mutex g_mutex;
        std::vector<StoredFavorite> g_favorites;
        std::unordered_map<Identity, std::size_t, IdentityHash> g_index;
        std::uint32_t g_generation{1};
        std::unordered_map<std::uint32_t, std::uint64_t> g_fileHashes;
        StoredFavorite* FindExact(std::uint32_t, std::uint64_t);
        void RecordUse(std::uint32_t form, std::uint64_t key)
        {
            if (auto* row = FindExact(form, key); row && row->uses < UINT32_MAX) ++row->uses;
        }
        std::uint32_t g_nextAddOrder{ 1 };
        bool g_initialized{ false };
        std::uint32_t g_weaponSwitchSerial{ 0 };
        StoredFavorite g_weaponSwitchFavorite{};
        bool g_weaponSwitchActive{ false };
        bool g_weaponSwitchEquipIssued{ false };
        bool g_weaponSwitchDrawRequested{ false };
        bool g_weaponSwitchUnequip{ false };
        bool g_weaponSwitchBeforeDrawn{ false };
        bool g_weaponSwitchHolsterRequired{ false };
        bool g_weaponSwitchHolsterRequested{ false };
        bool g_weaponSwitchUnequipIssued{ false };
        bool g_weaponSwitchRawResult{ false };
        constexpr std::uint32_t MAX_WEAPON_SWITCH_ATTEMPTS = 60;
        DrinkPotion_t g_originalDrinkPotion{ nullptr };
        bool g_alchemyActionTraceHookInstalled{ false };
        thread_local bool g_aozoraAlchemyCall{ false };
        using EquipObject_t = bool (*)(
            RE::ActorEquipManager*,
            RE::Actor*,
            const RE::BGSObjectInstance&,
            std::uint32_t,
            std::uint32_t,
            const RE::BGSEquipSlot*,
            bool,
            bool,
            bool,
            bool,
            bool);
        EquipObject_t g_originalAlchemyEquipObject{ nullptr };
        bool g_alchemyEquipTraceHookInstalled{ false };

        void Log(std::string_view a_message)
        {
            if (static_cast<std::uint8_t>(ClassifyLogLevel(a_message)) >
                static_cast<std::uint8_t>(ReadLogLevel())) {
                return;
            }
            REX::INFO("[AozoraFavoritesSWF] {}", a_message);
            std::ofstream file("Data/F4SE/Plugins/AozoraFavoritesSWF.log", std::ios::app);
            if (file.is_open()) {
                file << '[' << GetTickCount64() << "] STORE " << a_message << '\n';
            }
        }

        void PlayFavoriteActionFeedback(std::string_view a_action)
        {
            RE::UIUtils::PlayMenuSound("UIMenuOK");
            Log("FAVORITE_ACTION_FEEDBACK sound=UIMenuOK action=" + std::string(a_action));
        }

        std::string FormatAddress(std::uintptr_t a_address)
        {
            char buffer[32]{};
            std::snprintf(buffer, sizeof(buffer), "0x%llX",
                static_cast<unsigned long long>(a_address));
            return buffer;
        }

        std::string ModuleAndOffset(std::uintptr_t a_address)
        {
            if (!a_address) {
                return "null";
            }
            HMODULE module = nullptr;
            if (!GetModuleHandleExA(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCSTR>(a_address), &module) ||
                !module) {
                return FormatAddress(a_address);
            }
            char path[MAX_PATH]{};
            const auto length = GetModuleFileNameA(module, path, MAX_PATH);
            std::string moduleName = length ? std::string(path, length) : "unknown-module";
            if (const auto separator = moduleName.find_last_of("\\/");
                separator != std::string::npos) {
                moduleName.erase(0, separator + 1);
            }
            const auto moduleBase = reinterpret_cast<std::uintptr_t>(module);
            const auto offset = a_address >= moduleBase ? a_address - moduleBase : 0;
            return moduleName + "+" + FormatAddress(offset) + "@" + FormatAddress(a_address);
        }

        std::string FunctionRange(std::uintptr_t a_address)
        {
            if (!a_address) {
                return "null";
            }
            DWORD64 imageBase = 0;
            const auto* runtimeFunction = RtlLookupFunctionEntry(
                static_cast<DWORD64>(a_address), &imageBase, nullptr);
            if (!runtimeFunction) {
                return ModuleAndOffset(a_address) + "[no-unwind-entry]";
            }
            const auto begin = static_cast<std::uintptr_t>(imageBase) + runtimeFunction->BeginAddress;
            const auto end = static_cast<std::uintptr_t>(imageBase) + runtimeFunction->EndAddress;
            return ModuleAndOffset(begin) + ".." + ModuleAndOffset(end);
        }

        std::string CodeBytes(std::uintptr_t a_address, std::size_t a_before, std::size_t a_after)
        {
            if (!a_address) {
                return "null";
            }
            const auto start = a_address >= a_before ? a_address - a_before : a_address;
            const auto length = a_address >= a_before ? a_before + a_after : a_after;
            MEMORY_BASIC_INFORMATION memory{};
            if (!VirtualQuery(reinterpret_cast<const void*>(start), &memory, sizeof(memory)) ||
                memory.State != MEM_COMMIT ||
                (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
                return "unreadable";
            }
            const auto regionEnd = reinterpret_cast<std::uintptr_t>(memory.BaseAddress) + memory.RegionSize;
            if (start > regionEnd || length > regionEnd - start) {
                return "unreadable";
            }
            std::string result;
            result.reserve(length * 3);
            for (std::size_t index = 0; index < length; ++index) {
                char byte[4]{};
                std::snprintf(byte, sizeof(byte), "%02X",
                    *reinterpret_cast<const std::uint8_t*>(start + index));
                if (!result.empty()) {
                    result.push_back(' ');
                }
                result += byte;
            }
            return result;
        }

        void LogAlchemyCallChain(std::uintptr_t a_returnAddress)
        {
            void* frames[12]{};
            const auto frameCount = CaptureStackBackTrace(2, 12, frames, nullptr);
            Log("ALCH_ACTION_CALLER returnAddress=" + FormatAddress(a_returnAddress) +
                " callerFunction=" + ModuleAndOffset(a_returnAddress) +
                " callerFunctionRange=" + FunctionRange(a_returnAddress) +
                " callsiteBytes=" + CodeBytes(a_returnAddress, 16, 8) +
                " upstreamReturnAddress=" +
                (frameCount > 1 ? ModuleAndOffset(reinterpret_cast<std::uintptr_t>(frames[1])) : "null") +
                " upstreamFunctionRange=" +
                (frameCount > 1 ? FunctionRange(reinterpret_cast<std::uintptr_t>(frames[1])) : "null"));
            for (USHORT index = 0; index < frameCount; ++index) {
                const auto address = reinterpret_cast<std::uintptr_t>(frames[index]);
                Log("ALCH_ACTION_CALLSTACK index=" + std::to_string(index) +
                    " address=" + FormatAddress(address) +
                    " function=" + ModuleAndOffset(address) +
                    " callerBytes=" + CodeBytes(address, 16, 8));
            }
        }

        bool DrinkPotionTraceHook(
            RE::Actor* a_actor,
            RE::AlchemyItem* a_potion,
            std::uint32_t a_stackID)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const bool isPlayer = player && a_actor == static_cast<RE::Actor*>(player);
            const bool isAozora = g_aozoraAlchemyCall;
            const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
            Log("ALCH_DRINK_POTION_BEGIN caller=" + std::string(isAozora ? "Aozora" : "external") +
                " formID=" + std::to_string(a_potion ? a_potion->GetFormID() : 0) +
                " stackID=" + std::to_string(a_stackID));
            LogAlchemyCallChain(caller);
            Log("ALCH_ACTION_PIPELINE caller=" + std::string(isAozora ? "Aozora" : "external") +
                " nativeFunction=Actor::DrinkPotion form=" +
                std::to_string(a_potion ? a_potion->GetFormID() : 0) +
                " stackID=" + std::to_string(a_stackID) +
                " actor=" + std::string(isPlayer ? "player" : "other") +
                " returnAddress=0x" + std::to_string(caller));
            const bool result = g_originalDrinkPotion ?
                g_originalDrinkPotion(a_actor, a_potion, a_stackID) : false;
            Log("ALCH_ACTION_PIPELINE caller=" + std::string(isAozora ? "Aozora" : "external") +
                " nativeFunction=Actor::DrinkPotion result=" +
                std::to_string(result ? 1 : 0));
            Log("ALCH_DRINK_POTION_END caller=" + std::string(isAozora ? "Aozora" : "external") +
                " formID=" + std::to_string(a_potion ? a_potion->GetFormID() : 0) +
                " result=" + std::to_string(result ? 1 : 0));
            return result;
        }

        bool AlchemyEquipObjectTraceHook(
            RE::ActorEquipManager* a_manager,
            RE::Actor* a_actor,
            const RE::BGSObjectInstance& a_object,
            std::uint32_t a_stackID,
            std::uint32_t a_number,
            const RE::BGSEquipSlot* a_equipSlot,
            bool a_queueEquip,
            bool a_forceEquip,
            bool a_playSounds,
            bool a_applyNow,
            bool a_locked)
        {
            const auto returnAddress = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
            auto* object = a_object.object ? a_object.object->As<RE::TESBoundObject>() : nullptr;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const bool isPlayer = player && a_actor == static_cast<RE::Actor*>(player);
            Log("ALCH_NATIVE_USE_TRACE_BEGIN nativeFunction=ActorEquipManager::EquipObject"
                " actor=" + FormatAddress(reinterpret_cast<std::uintptr_t>(a_actor)) +
                " actorIsPlayer=" + std::to_string(isPlayer ? 1 : 0) +
                " objectFormID=" + std::to_string(object ? object->GetFormID() : 0) +
                " formType=" + std::string(object ? object->GetFormTypeString() : "null") +
                " stackID=" + std::to_string(a_stackID) +
                " number=" + std::to_string(a_number) +
                " equipSlot=" + FormatAddress(reinterpret_cast<std::uintptr_t>(a_equipSlot)) +
                " queueEquip=" + std::to_string(a_queueEquip ? 1 : 0) +
                " forceEquip=" + std::to_string(a_forceEquip ? 1 : 0) +
                " playSounds=" + std::to_string(a_playSounds ? 1 : 0) +
                " applyNow=" + std::to_string(a_applyNow ? 1 : 0) +
                " locked=" + std::to_string(a_locked ? 1 : 0) +
                " caller=" + ModuleAndOffset(returnAddress) +
                " returnAddress=" + FormatAddress(returnAddress));
            const bool result = g_originalAlchemyEquipObject ?
                g_originalAlchemyEquipObject(a_manager, a_actor, a_object, a_stackID, a_number,
                    a_equipSlot, a_queueEquip, a_forceEquip, a_playSounds, a_applyNow, a_locked) : false;
            Log("ALCH_NATIVE_USE_TRACE_END nativeFunction=ActorEquipManager::EquipObject result=" +
                std::to_string(result ? 1 : 0));
            return result;
        }

        std::uint64_t HashValue(std::uint64_t a_hash, std::uint64_t a_value)
        {
            a_hash ^= a_value + 0x9E3779B97F4A7C15ull + (a_hash << 6) + (a_hash >> 2);
            a_hash *= 0x100000001B3ull;
            return a_hash;
        }

        // Form IDs change with load order. Never restore a missing plugin by its old index.
        const RE::TESFile* Owner(std::uint32_t form)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data || !form || (form >> 24) == 0xff) return nullptr;
            return (form >> 24) == 0xfe ?
                data->LookupLoadedLightModByIndex((form >> 12) & 0xfff) :
                data->LookupLoadedModByIndex(static_cast<std::uint8_t>(form >> 24));
        }

        std::uint64_t StableForm(std::uint32_t form)
        {
            if (!form || (form >> 24) == 0xff) return form;
            const auto mask = (form >> 24) == 0xfe ? 0xfffu : 0xffffffu;
            const auto prefix = form & ~mask;
            auto [it, inserted] = g_fileHashes.try_emplace(prefix, prefix);
            if (inserted) {
                if (auto* file = Owner(form)) {
                    std::uint64_t hash = 1469598103934665603ull;
                    for (auto c : LowerAscii(std::string(file->GetFilename())))
                        hash = HashValue(hash, static_cast<unsigned char>(c));
                    it->second = hash;
                } else {
                    g_fileHashes.erase(it);
                    return form;
                }
            }
            return HashValue(it->second, form & mask);
        }

        std::uint64_t InstanceKeyForStack(const RE::BGSInventoryItem& a_item, std::uint32_t a_stackID)
        {
            if (!a_item.object ||
                (!a_item.object->Is(RE::ENUM_FORM_ID::kWEAP) &&
                    !a_item.object->Is(RE::ENUM_FORM_ID::kARMO))) {
                return 0;
            }

            constexpr std::uint64_t FNV_OFFSET = 1469598103934665603ull;
            auto hash = HashValue(FNV_OFFSET, StableForm(a_item.object->GetFormID()));
            const auto* stack = a_item.GetStackByID(a_stackID);
            if (!stack) {
                return hash;
            }
            if (auto* objectExtra = stack->extra ?
                    stack->extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
                objectExtra && objectExtra->values) {
                for (const auto& data : objectExtra->GetIndexData()) {
                    hash = HashValue(hash, StableForm(data.objectID));
                    hash = HashValue(hash, data.index);
                    hash = HashValue(hash, data.rank);
                    hash = HashValue(hash, data.disabled ? 1 : 0);
                }
            }
            if (stack->extra) {
                if (auto* legendary = stack->extra->GetLegendaryMod()) {
                    hash = HashValue(hash, 0x4C4547454E444152ull);
                    hash = HashValue(hash, StableForm(legendary->GetFormID()));
                }
            }
            const char* display = stack && stack->extra ?
                a_item.GetDisplayFullName(stack->extra.get()) :
                a_item.GetDisplayFullName(a_stackID);
            if (display && display[0]) {
                for (const auto ch : std::string_view(display)) {
                    hash = HashValue(hash, static_cast<unsigned char>(ch));
                }
                hash = HashValue(hash, 0);
            }
            return hash == 0 ? 1 : hash;
        }

        InventoryRef FindInventoryStack(RE::TESBoundObject* a_object, std::uint64_t a_instanceKey)
        {
            InventoryRef match;
            const auto* record = a_object ? FindExact(a_object->GetFormID(), a_instanceKey) : nullptr;
            const bool grouped = record && groupedIDs.contains(record->id);
            const bool equipment = a_object && (a_object->Is(RE::ENUM_FORM_ID::kWEAP) ||
                a_object->Is(RE::ENUM_FORM_ID::kARMO));
            if (equipment && !a_instanceKey) {
                return {};
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList || !a_object) {
                return {};
            }
            for (auto& item : player->inventoryList->data) {
                if (!item.object || item.object->GetFormID() != a_object->GetFormID()) {
                    continue;
                }
                std::uint32_t stackID = 0;
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID) {
                    if (stack->GetCount() <= 0) continue;
                    if (a_instanceKey && InstanceKeyForStack(item, stackID) != a_instanceKey) {
                        continue;
                    }
                    if (equipment && match.stack && !grouped) return {};
                    const auto count = static_cast<std::uint32_t>(stack->GetCount());
                    if (count > UINT32_MAX - match.total) return {};
                    if (!match.stack || stack->IsEquipped()) {
                        match = { std::addressof(item), stack, stackID, match.total };
                    }
                    match.total += count;
                    if (!equipment) {
                        return match;
                    }
                }
            }
            return match;
        }

        std::uint32_t InventoryCountForForm(RE::TESBoundObject* a_object)
        {
            std::uint32_t count = 0;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList || !a_object) {
                return 0;
            }
            for (auto& item : player->inventoryList->data) {
                if (!item.object || item.object->GetFormID() != a_object->GetFormID()) {
                    continue;
                }
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    if (stack->GetCount() > 0) count += stack->GetCount();
                }
            }
            return count;
        }

        bool IsWeaponDrawn(RE::PlayerCharacter* a_player)
        {
            return a_player && a_player->weaponState == RE::WEAPON_STATE::kDrawn;
        }

        bool IsWeaponDrawnOrSheathing(RE::PlayerCharacter* a_player)
        {
            if (!a_player) {
                return false;
            }
            return a_player->weaponState == RE::WEAPON_STATE::kDrawn ||
                a_player->weaponState == RE::WEAPON_STATE::kWantToSheathe ||
                a_player->weaponState == RE::WEAPON_STATE::kSheathing;
        }

        const char* WeaponStateName(RE::PlayerCharacter* a_player)
        {
            if (!a_player) {
                return "Missing";
            }
            switch (a_player->weaponState) {
            case RE::WEAPON_STATE::kSheathed:
                return "Sheathed";
            case RE::WEAPON_STATE::kWantToDraw:
                return "WantToDraw";
            case RE::WEAPON_STATE::kDrawing:
                return "Drawing";
            case RE::WEAPON_STATE::kDrawn:
                return "Drawn";
            case RE::WEAPON_STATE::kWantToSheathe:
                return "WantToSheathe";
            case RE::WEAPON_STATE::kSheathing:
                return "Sheathing";
            default:
                return "Unknown";
            }
        }

        // Inventory flags can outlive a stack split. Corroborate weapons against the live actor.
        bool ConfirmEquipped(const InventoryRef& selected)
        {
            if (!selected.stack || !selected.stack->IsEquipped()) return false;
            auto* object = selected.item->object;
            if (!object->Is(RE::ENUM_FORM_ID::kWEAP)) return true;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* data = player && player->currentProcess ? player->currentProcess->middleHigh : nullptr;
            if (!data) return false;
            auto* instance = selected.item->GetInstanceData(selected.stackID);
            for (auto* other = selected.item->stackData.get(); other; other = other->nextStack.get()) {
                if (other != selected.stack && other->IsEquipped()) return false;
            }
            const RE::BSAutoLock guard(data->equippedItemsLock);
            for (const auto& equipped : data->equippedItems) {
                if (equipped.item.object == object && equipped.item.instanceData.get() == instance) return true;
            }
            return false;
        }

        bool IsEquipped(RE::TESBoundObject* a_object, std::uint64_t a_instanceKey)
        {
            const auto selected = FindInventoryStack(a_object, a_instanceKey);
            return ConfirmEquipped(selected);
        }

        bool IsTargetEquipped(std::uint32_t a_formID, std::uint64_t a_instanceKey)
        {
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_formID);
            if (!object) {
                return false;
            }
            return IsEquipped(object, a_instanceKey);
        }

        bool EquipWeaponDirectOnce(RE::TESBoundObject* a_object, std::uint64_t a_instanceKey)
        {
            if (!a_object || !a_object->Is(RE::ENUM_FORM_ID::kWEAP)) {
                return false;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const auto selected = FindInventoryStack(a_object, a_instanceKey);
            if (!player || !manager || !selected.item || !selected.stack) {
                Log("weapon equip skipped: inventory stack missing");
                return false;
            }
            RE::BGSObjectInstance instance(a_object, selected.item->GetInstanceData(selected.stackID));
            const bool result = manager->EquipObject(player, instance, selected.stackID, 1, nullptr,
                false, false, true, true, false);
            Log("weapon equip request form=" + std::to_string(a_object->GetFormID()) +
                " stack=" + std::to_string(selected.stackID) +
                " result=" + std::to_string(result ? 1 : 0));
            Log("WEAPON_ACTION equipRequested=1 holsterRequested=0 drawRequested=0"
                " state=" + std::string(WeaponStateName(player)) +
                " result=" + std::to_string(result ? 1 : 0));
            return result;
        }

        // Completion callbacks hold g_mutex. Snapshot takes the same lock.
        void QueueSnapshotRefresh()
        {
            if (auto* tasks = F4SE::GetTaskInterface()) {
                tasks->AddTask([] { FavoritesMenu::RefreshSnapshotIfOpen(); });
            }
        }

        void FinishWeaponSwitch(std::uint32_t a_serial, [[maybe_unused]] bool a_countUse)
        {
            if (!g_weaponSwitchActive || a_serial != g_weaponSwitchSerial) {
                return;
            }
            const auto formID = g_weaponSwitchFavorite.formID;
            const auto instanceKey = g_weaponSwitchFavorite.instanceKey;
            const bool shouldBeEquipped = !g_weaponSwitchUnequip;
            const bool afterEquipped = IsTargetEquipped(formID, instanceKey);
            auto* player = RE::PlayerCharacter::GetSingleton();
            const bool afterDrawn = IsWeaponDrawn(player);
            const bool success = shouldBeEquipped ? afterEquipped : (a_countUse && !afterEquipped);
            Log("WEAPON_VERIFY equipped=" + std::to_string(afterEquipped) +
                " drawn=" + std::to_string(afterDrawn) + " target=" + std::to_string(formID));
            const auto inventoryCount = InventoryCountForForm(
                RE::TESForm::GetFormByID<RE::TESBoundObject>(formID));
            if (success) {
                RecordUse(formID, instanceKey);
            }
            Log("FAVORITE_ACTION_COMPLETE form=" + std::to_string(formID) +
                " action=" + (shouldBeEquipped ? "EquipWeapon" : "UnequipWeapon") +
                " rawResult=" + std::to_string(g_weaponSwitchRawResult ? 1 : 0) +
                " beforeEquipped=" + std::to_string((!g_weaponSwitchUnequip) ? 0 : 1) +
                " beforeDrawn=" + std::to_string(g_weaponSwitchBeforeDrawn ? 1 : 0) +
                " afterEquipped=" + std::to_string(afterEquipped ? 1 : 0) +
                " afterDrawn=" + std::to_string(afterDrawn ? 1 : 0) +
                " weaponState=" + WeaponStateName(player) +
                " inventoryCountAfter=" + std::to_string(inventoryCount) +
                " success=" + std::to_string(success ? 1 : 0));
            g_weaponSwitchActive = false;
            g_weaponSwitchEquipIssued = false;
            g_weaponSwitchDrawRequested = false;
            g_weaponSwitchUnequip = false;
            g_weaponSwitchBeforeDrawn = false;
            g_weaponSwitchHolsterRequired = false;
            g_weaponSwitchHolsterRequested = false;
            g_weaponSwitchUnequipIssued = false;
            Log("weapon switch finished postEquipped=" + std::to_string(afterEquipped ? 1 : 0) +
                " postDrawn=" + std::to_string(afterDrawn ? 1 : 0) +
                " success=" + std::to_string(success ? 1 : 0));
            QueueSnapshotRefresh();
        }

        void ScheduleWeaponSwitch(std::uint32_t a_serial, std::uint32_t a_attempt);

        void ExecuteWeaponSwitch(std::uint32_t a_serial, std::uint32_t a_attempt)
        {
            if (!g_weaponSwitchActive || a_serial != g_weaponSwitchSerial) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(g_weaponSwitchFavorite.formID);
            if (!player || !object || !object->Is(RE::ENUM_FORM_ID::kWEAP)) {
                FinishWeaponSwitch(a_serial, false);
                return;
            }
            if (g_weaponSwitchUnequip) {
                if (g_weaponSwitchHolsterRequired) {
                    const auto state = player->weaponState;
                    if (state == RE::WEAPON_STATE::kSheathed) {
                        g_weaponSwitchHolsterRequired = false;
                    } else {
                        // A drawn equipped weapon must be put away before its
                        // inventory stack is unequipped. Calling UnequipObject
                        // first can silently remove the weapon while it is
                        // still in the player's hands.
                        if (!g_weaponSwitchHolsterRequested &&
                            state != RE::WEAPON_STATE::kWantToSheathe &&
                            state != RE::WEAPON_STATE::kSheathing) {
                            const bool result = player->SetWeaponState(RE::WEAPON_STATE::kWantToSheathe);
                            g_weaponSwitchHolsterRequested = true;
                            Log("WEAPON_ACTION equipRequested=0 holsterRequested=1 drawRequested=0"
                                " state=" + std::string(WeaponStateName(player)) +
                                " result=" + std::to_string(result ? 1 : 0));
                        }
                        if (a_attempt < MAX_WEAPON_SWITCH_ATTEMPTS) {
                            ScheduleWeaponSwitch(a_serial, a_attempt + 1);
                        } else {
                            FinishWeaponSwitch(a_serial, false);
                        }
                        return;
                    }
                }
                if (!IsTargetEquipped(g_weaponSwitchFavorite.formID, g_weaponSwitchFavorite.instanceKey)) {
                    FinishWeaponSwitch(a_serial, true);
                    return;
                }
                if (!g_weaponSwitchUnequipIssued) {
                    const auto selected = FindInventoryStack(object, g_weaponSwitchFavorite.instanceKey);
                    if (!selected.item || !selected.stack) {
                        Log("weapon unequip skipped: inventory stack missing");
                        FinishWeaponSwitch(a_serial, false);
                        return;
                    }
                    if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
                        RE::BGSObjectInstance instance(object,
                            selected.item->GetInstanceData(selected.stackID));
                        const bool result = manager->UnequipObject(
                            player, &instance, 1, nullptr, selected.stackID,
                            false, true, true, true, nullptr);
                        Log("weapon unequip request form=" +
                            std::to_string(object->GetFormID()) +
                            " stack=" + std::to_string(selected.stackID) +
                            " result=" + std::to_string(result ? 1 : 0));
                        Log("WEAPON_ACTION equipRequested=0 holsterRequested=0 drawRequested=0"
                            " state=" + std::string(WeaponStateName(player)) +
                            " result=" + std::to_string(result ? 1 : 0));
                        g_weaponSwitchRawResult = result;
                        // The request was issued even when the engine returns
                        // false; the post-state decides whether it worked.
                        g_weaponSwitchUnequipIssued = true;
                    } else {
                        FinishWeaponSwitch(a_serial, false);
                        return;
                    }
                }
                if (g_weaponSwitchUnequipIssued && !IsTargetEquipped(g_weaponSwitchFavorite.formID, g_weaponSwitchFavorite.instanceKey)) {
                    FinishWeaponSwitch(a_serial, true);
                    return;
                }
                if (a_attempt < MAX_WEAPON_SWITCH_ATTEMPTS) {
                    ScheduleWeaponSwitch(a_serial, a_attempt + 1);
                } else {
                    FinishWeaponSwitch(a_serial, false);
                }
                return;
            }
            if (!g_weaponSwitchEquipIssued) {
                if (!IsTargetEquipped(g_weaponSwitchFavorite.formID, g_weaponSwitchFavorite.instanceKey)) {
                    const bool rawResult = EquipWeaponDirectOnce(object, g_weaponSwitchFavorite.instanceKey);
                    g_weaponSwitchRawResult = rawResult;
                }
                g_weaponSwitchEquipIssued = true;
            }

            if (!IsTargetEquipped(g_weaponSwitchFavorite.formID, g_weaponSwitchFavorite.instanceKey)) {
                if (a_attempt < MAX_WEAPON_SWITCH_ATTEMPTS) {
                    ScheduleWeaponSwitch(a_serial, a_attempt + 1);
                } else {
                    FinishWeaponSwitch(a_serial, false);
                }
                return;
            }

            if (IsWeaponDrawn(player)) {
                FinishWeaponSwitch(a_serial, true);
                return;
            }
            const auto state = player->weaponState;
            if (state == RE::WEAPON_STATE::kSheathed) {
                if (!g_weaponSwitchDrawRequested) {
                    if (player->currentProcess) {
                        player->currentProcess->RequestLoadAnimationsForWeaponChange(*player);
                    }
                    const bool result = player->SetWeaponState(RE::WEAPON_STATE::kWantToDraw);
                    g_weaponSwitchDrawRequested = true;
                    Log("WEAPON_ACTION equipRequested=1 holsterRequested=0 drawRequested=1"
                        " state=" + std::string(WeaponStateName(player)) +
                        " result=" + std::to_string(result ? 1 : 0));
                }
            } else if (state == RE::WEAPON_STATE::kWantToSheathe ||
                state == RE::WEAPON_STATE::kSheathing) {
                // A previous sheathe transition can still be finishing when
                // EquipObject accepts the new weapon. Wait for kSheathed,
                // then issue a real draw request.
                if (a_attempt % 4 == 0) {
                    Log("WEAPON_ACTION equipRequested=1 holsterRequested=0 drawRequested=0"
                        " state=" + std::string(WeaponStateName(player)) +
                        " result=0 reason=waiting-for-sheathed");
                }
            }
            if (a_attempt < MAX_WEAPON_SWITCH_ATTEMPTS) {
                ScheduleWeaponSwitch(a_serial, a_attempt + 1);
            } else {
                FinishWeaponSwitch(a_serial, false);
            }
        }

        void ScheduleWeaponSwitch(std::uint32_t a_serial, std::uint32_t a_attempt)
        {
            std::thread([a_serial, a_attempt] {
                Sleep(30);
                if (auto* tasks = F4SE::GetTaskInterface()) {
                    tasks->AddTask([a_serial, a_attempt] {
                        std::lock_guard lock(g_mutex);
                        ExecuteWeaponSwitch(a_serial, a_attempt);
                    });
                }
            }).detach();
        }

        bool StartWeaponSwitch(std::uint32_t a_formID, std::uint64_t a_instanceKey)
        {
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_formID);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!object || !player || !object->Is(RE::ENUM_FORM_ID::kWEAP)) {
                return false;
            }
            ++g_weaponSwitchSerial;
            g_weaponSwitchFavorite = { a_formID, a_instanceKey, QUICKKEY_NONE, 0 };
            g_weaponSwitchActive = true;
            g_weaponSwitchEquipIssued = false;
            g_weaponSwitchDrawRequested = false;
            g_weaponSwitchUnequip = IsTargetEquipped(a_formID, a_instanceKey);
            g_weaponSwitchBeforeDrawn = IsWeaponDrawnOrSheathing(player);
            g_weaponSwitchHolsterRequired = g_weaponSwitchUnequip && g_weaponSwitchBeforeDrawn;
            g_weaponSwitchHolsterRequested = false;
            g_weaponSwitchUnequipIssued = false;
            g_weaponSwitchRawResult = false;
            Log("WEAPON_ACTION start form=" + std::to_string(a_formID) +
                " equipRequested=0 holsterRequested=0 drawRequested=0"
                " beforeEquipped=" + std::to_string(g_weaponSwitchUnequip ? 1 : 0) +
                " beforeDrawn=" + std::to_string(g_weaponSwitchBeforeDrawn ? 1 : 0) +
                " state=" + std::string(WeaponStateName(player)));
            ScheduleWeaponSwitch(g_weaponSwitchSerial, 0);
            return true;
        }

        void CompleteArmorAction(
            std::uint32_t a_formID,
            std::uint64_t a_instanceKey,
            bool a_shouldBeEquipped,
            bool a_rawResult,
            std::uint32_t a_attempt);

        void ScheduleArmorActionVerification(
            std::uint32_t a_formID,
            std::uint64_t a_instanceKey,
            bool a_shouldBeEquipped,
            bool a_rawResult,
            std::uint32_t a_attempt)
        {
            std::thread([a_formID, a_instanceKey, a_shouldBeEquipped, a_rawResult, a_attempt, generation = g_generation] {
                Sleep(50);
                if (auto* tasks = F4SE::GetTaskInterface()) {
                    tasks->AddTask([a_formID, a_instanceKey, a_shouldBeEquipped, a_rawResult, a_attempt, generation] {
                        std::lock_guard lock(g_mutex);
                        if (generation != g_generation) return;
                        CompleteArmorAction(a_formID, a_instanceKey, a_shouldBeEquipped, a_rawResult, a_attempt);
                    });
                }
            }).detach();
        }

        void CompleteArmorAction(
            std::uint32_t a_formID,
            std::uint64_t a_instanceKey,
            bool a_shouldBeEquipped,
            bool a_rawResult,
            std::uint32_t a_attempt)
        {
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_formID);
            if (!object) {
                return;
            }
            const bool afterEquipped = IsTargetEquipped(a_formID, a_instanceKey);
            const auto inventoryCount = InventoryCountForForm(object);
            const bool success = afterEquipped == a_shouldBeEquipped;
            if (!success && a_attempt < 20) {
                ScheduleArmorActionVerification(
                    a_formID, a_instanceKey, a_shouldBeEquipped, a_rawResult, a_attempt + 1);
                return;
            }
            Log("FAVORITE_ACTION_COMPLETE form=" + std::to_string(a_formID) +
                " action=" + (a_shouldBeEquipped ? "EquipArmor" : "UnequipArmor") +
                " rawResult=" + std::to_string(a_rawResult ? 1 : 0) +
                " afterEquipped=" + std::to_string(afterEquipped ? 1 : 0) +
                " inventoryCountAfter=" + std::to_string(inventoryCount) +
                " success=" + std::to_string(success ? 1 : 0));
            if (success) {
                RecordUse(a_formID, a_instanceKey);
            }
            QueueSnapshotRefresh();
        }

        std::unordered_map<std::uint32_t, ConsumptionWindow> pendingUses;
        bool pollQueued = false;

        void ObserveUse(std::uint32_t form, std::uint32_t count)
        {
            auto it = pendingUses.find(form);
            if (it == pendingUses.end()) return;
            auto& window = it->second;
            auto* row = Archive::Lookup(g_favorites, g_generation, form, window.token);
            if (!row) {
                pendingUses.erase(it);
                return;
            }
            const auto before = window.previous;
            const auto result = window.observe(count, GetTickCount64());
            if (result.credited || result.expired) {
                row->uses += (std::min)(result.credited, UINT32_MAX - row->uses);
                Log("ALCH_ACTION_COMPLETE form=" + std::to_string(form) +
                    " before=" + std::to_string(before) + " after=" + std::to_string(count) +
                    " credited=" + std::to_string(result.credited) +
                    " expired=" + std::to_string(result.expired) +
                    " pending=" + std::to_string(window.deadlines.size()) +
                    " uses=" + std::to_string(row->uses));
                if (result.credited) QueueSnapshotRefresh();
            }
            if (window.deadlines.empty()) pendingUses.erase(it);
        }

        void SamplePendingUses()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList) {
                pendingUses.clear();
                return;
            }
            for (auto it = pendingUses.begin(); it != pendingUses.end();) {
                const auto form = (it++)->first;
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(form);
                if (object) ObserveUse(form, InventoryCountForForm(object));
                else pendingUses.erase(form);
            }
        }

        // Only one timer across all outstanding actions. Read game state on the main thread.
        void ScheduleUsePoll()
        {
            if (pollQueued || pendingUses.empty()) return;
            pollQueued = true;
            std::thread([generation = g_generation] {
                Sleep(100);
                if (auto* tasks = F4SE::GetTaskInterface()) {
                    tasks->AddTask([generation] {
                        std::lock_guard lock(g_mutex);
                        if (generation != g_generation) return;
                        pollQueued = false;
                        SamplePendingUses();
                        ScheduleUsePoll();
                    });
                }
            }).detach();
        }

        std::string NameFor(RE::BGSInventoryItem& a_item, std::uint32_t a_stackID)
        {
            auto* stack = a_item.stackData.get();
            for (std::uint32_t index = 0; stack && index < a_stackID; ++index) {
                stack = stack->nextStack.get();
            }
            const char* display = stack && stack->extra ?
                a_item.GetDisplayFullName(stack->extra.get()) :
                a_item.GetDisplayFullName(a_stackID);
            if (display && display[0]) {
                return display;
            }
            if (auto* fullName = a_item.object ? a_item.object->As<RE::TESFullName>() : nullptr) {
                if (const char* name = fullName->GetFullName(); name && name[0]) {
                    return name;
                }
            }
            return {};
        }

        std::string TypeFor(RE::TESForm* a_form)
        {
            if (!a_form) {
                return "OTHER";
            }
            if (a_form->Is(RE::ENUM_FORM_ID::kWEAP)) {
                return "WEAP";
            }
            if (a_form->Is(RE::ENUM_FORM_ID::kARMO)) {
                return "ARMO";
            }
            if (a_form->Is(RE::ENUM_FORM_ID::kALCH)) {
                return "ALCH";
            }
            return "OTHER";
        }

        std::string FallbackIconCategory(RE::TESBoundObject* a_object,
            std::string_view a_name)
        {
            if (!a_object) {
                return "Utility";
            }
            std::string lowerName(a_name);
            std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
                [](unsigned char ch) {
                    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') :
                        static_cast<char>(ch);
                });
            const auto hasName = [&](std::initializer_list<std::string_view> words) {
                return std::any_of(words.begin(), words.end(), [&](std::string_view word) {
                    return lowerName.find(word) != std::string::npos;
                });
            };
            const auto* keywordForm = a_object->As<RE::BGSKeywordForm>();
            const auto hasKeyword = [&](std::initializer_list<std::string_view> keywords) {
                return keywordForm && std::any_of(keywords.begin(), keywords.end(),
                    [&](std::string_view keyword) { return keywordForm->HasKeywordString(keyword); });
            };

            // Mod workbench/menu entries are frequently ALCH or MISC forms.
            // Resolve them before the broad form-type buckets so they never
            // fall through to the medicine silhouette.
            if (hasName({ "工作台", "管理", "换装", "workbench", "workshop", "mod menu", "utility" })) {
                return "Utility";
            }

            if (a_object->Is(RE::ENUM_FORM_ID::kARMO)) {
                if (hasKeyword({ "ArmorTypeHelmet", "ArmorTypeHat", "ArmorTypeEyewear",
                    "ArmorTypeMask", "ArmorTypeHead" }) ||
                    hasName({ "helmet", "hat", "goggles", "glasses", "mask", "hood",
                        "头盔", "帽", "眼镜", "护目镜", "面具", "面罩" })) {
                    return "Headwear";
                }
                if (hasKeyword({ "ArmorTypeFoot", "ArmorTypeLeg" }) ||
                    hasName({ "shoe", "boot", "heel", "stocking", "sock", "legwear",
                        "鞋", "靴", "高跟", "袜", "长袜", "长裤", "裙",
                        "腿", "丝袜", "足" })) {
                    return "Footwear";
                }
                if (hasKeyword({ "ArmorTypeBody", "ArmorTypeChest", "ArmorTypeArmor" }) ||
                    hasName({ "armor", "armour", "护甲", "胸甲", "防弹" })) {
                    return "Armor";
                }
                return "Clothing";
            }

            if (a_object->Is(RE::ENUM_FORM_ID::kALCH)) {
                if (hasKeyword({ "VendorItemFood", "VendorItemDrink", "ObjectTypeFood" }) ||
                    hasName({ "food", "drink", "water", "alcohol", "soda", "nuka",
                        "food", "水", "饮料", "食物", "罐头", "啤酒", "酒" })) {
                    return "FoodDrink";
                }
                return "Medicine";
            }

            if (a_object->Is(RE::ENUM_FORM_ID::kWEAP)) {
                if (hasKeyword({ "ObjectTypeGrenade", "ObjectTypeMine", "WeaponTypeGrenade",
                    "WeaponTypeMine", "WeaponTypeThrown", "WeaponTypeExplosive" }) ||
                    hasName({ "grenade", "mine", "throwable", "手雷", "地雷", "投掷" })) {
                    return "Explosive";
                }
                if (hasKeyword({ "WeaponTypeMelee", "WeaponTypeMelee1H", "WeaponTypeMelee2H",
                    "WeapTypeMelee1H", "WeapTypeMelee2H" }) ||
                    hasName({ "melee", "unarmed", "刀", "剑", "棍", "锤", "拳套" })) {
                    return "Melee";
                }
                if (hasKeyword({ "WeaponTypePistol", "WeapTypePistol" }) ||
                    hasName({ "pistol", "revolver", "手枪", "左轮" })) {
                    return "Pistol";
                }
                if (hasKeyword({ "WeaponTypeHeavyGun", "WeapTypeHeavyGun", "WeaponTypeHeavy" }) ||
                    hasName({ "launcher", "gatling", "fatman", "fat man", "heavy", "火箭筒", "加特林" })) {
                    return "Heavy";
                }
                return "Rifle";
            }

            // Aozora Basic Icons intentionally keep non-combat inventory in
            // one small Utility bucket instead of inventing dozens of icons.
            return "Utility";
        }

        std::wstring Utf8ToWide(std::string_view a_text)
        {
            if (a_text.empty()) {
                return {};
            }
            const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                a_text.data(), static_cast<int>(a_text.size()), nullptr, 0);
            if (length <= 0) {
                return {};
            }
            std::wstring result(static_cast<std::size_t>(length), L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_text.data(),
                static_cast<int>(a_text.size()), result.data(), length);
            return result;
        }

        bool HasNonAscii(std::string_view a_text)
        {
            return std::any_of(a_text.begin(), a_text.end(), [](unsigned char a_char) {
                return a_char >= 0x80;
            });
        }

        int CompareLocalizedNames(std::string_view a_lhs, std::string_view a_rhs)
        {
            const auto lhs = Utf8ToWide(a_lhs);
            const auto rhs = Utf8ToWide(a_rhs);
            if (lhs.empty() || rhs.empty()) {
                const auto left = std::string(a_lhs);
                const auto right = std::string(a_rhs);
                return left.compare(right);
            }
            const wchar_t* locale = HasNonAscii(a_lhs) || HasNonAscii(a_rhs) ?
                L"zh-CN" : L"en-US";
            return CompareStringEx(locale, NORM_IGNORECASE,
                lhs.c_str(), static_cast<int>(lhs.size()),
                rhs.c_str(), static_cast<int>(rhs.size()), nullptr, nullptr, 0) - CSTR_EQUAL;
        }

        std::atomic_uint32_t workshopEpoch{0};
        std::vector<Workshop::Row> workshopBefore;

        std::vector<Workshop::Row> WorkshopRows()
        {
            std::vector<Workshop::Row> rows;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->inventoryList || g_favorites.empty()) return rows;
            std::unordered_set<std::uint32_t> wanted;
            for (const auto& fav : g_favorites) wanted.insert(fav.formID);
            const RE::BSAutoReadLock lock(player->inventoryList->rwLock);
            for (auto& item : player->inventoryList->data) {
                if (!item.object || !item.object->Is(RE::ENUM_FORM_ID::kWEAP) ||
                    !wanted.contains(item.object->GetFormID())) continue;
                std::uint32_t index = 0;
                for (auto* p = item.stackData.get(); p; p = p->nextStack.get(), ++index) {
                    rows.push_back({item.object->GetFormID(), InstanceKeyForStack(item, index),
                        reinterpret_cast<std::uintptr_t>(p), reinterpret_cast<std::uintptr_t>(p->extra.get()),
                        static_cast<std::int32_t>(p->GetCount())});
                }
            }
            return rows;
        }

        void RebuildIndex()
        {
            g_index.clear();
            for (std::size_t i = 0; i < g_favorites.size(); ++i) {
                const auto& row = g_favorites[i];
                if (row.formID) g_index[{row.formID, row.instanceKey}] = i;
            }
        }

        void EnsureInitialized()
        {
            if (g_initialized) {
                return;
            }
            g_initialized = true;
        }

        StoredFavorite* FindExact(std::uint32_t a_formID, std::uint64_t a_instanceKey)
        {
            const auto found = g_index.find({ a_formID, a_instanceKey });
            if (found != g_index.end() && found->second < g_favorites.size()) {
                return std::addressof(g_favorites[found->second]);
            }
            return nullptr;
        }

        // Live actions carry a generation and persistent favorite ID. The legacy
        // Scaleform string field transports this opaque token, never a stack index.
        std::uint64_t ActionID(const StoredFavorite& row)
        {
            return Archive::Token(g_generation, row.id);
        }

        StoredFavorite* FindRecord(std::uint32_t form, std::uint64_t token)
        {
            if (!token) return form ? FindExact(form, 0) : nullptr; // Form-only Papyrus API
            return Archive::Lookup(g_favorites, g_generation, form, token);
        }

        void Remember(StoredFavorite& row, RE::TESBoundObject* object, const InventoryRef& selected)
        {
            if (!object || !selected.item || !selected.stack) return;
            row.type = TypeFor(object);
            const auto name = NameFor(*selected.item, selected.stackID);
            if (!name.empty()) row.name = name;
            row.category = FallbackIconCategory(object, row.name);
            // Resolve icons from the active UI at display time, including existing saves.
        }

        void InitializeRecord(StoredFavorite& row)
        {
            if (auto* source = Owner(row.formID)) {
                row.plugin = source->GetFilename();
                row.local = row.formID & ((row.formID >> 24) == 0xfe ? 0xfffu : 0xffffffu);
            } else {
                row.local = row.formID;
            }
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(row.formID);
            row.type = TypeFor(object);
            Remember(row, object, FindInventoryStack(object, row.instanceKey));
        }

        struct LiveFavorite
        {
            RE::TESBoundObject* object{};
            InventoryRef selected{};
            std::uint32_t count{};
            Archive::Status status{Archive::Status::Missing};
        };

        LiveFavorite ResolveRecord(const StoredFavorite& row)
        {
            LiveFavorite live;
            if (!row.formID) return live;
            live.object = RE::TESForm::GetFormByID<RE::TESBoundObject>(row.formID);
            if (!live.object || TypeFor(live.object) != row.type) return live;
            live.selected = FindInventoryStack(live.object, row.instanceKey);
            const bool aid = row.type == "ALCH";
            const auto total = aid || !live.selected.stack ? InventoryCountForForm(live.object) :
                live.selected.total;
            live.status = Archive::Classify(true, aid, live.selected.stack && total, total);
            if (live.status == Archive::Status::Ready) live.count = total;
            return live;
        }

        const char* HudText(const wchar_t* key)
        {
            // HUD quickkeys work even before the first Scaleform menu loads its translations.
            static const auto messages = [] {
                std::unordered_map<std::wstring, std::string> strings{
                    {L"$AOZORA_HUD_HOTKEY", "Aozora: Hotkey updated."},
                    {L"$AOZORA_HUD_FAVORITES", "Aozora: Favorites updated."},
                    {L"$AOZORA_HUD_INVALID", "Aozora: Cannot identify or use this item."},
                    {L"$AOZORA_ITEM_EMPTY", "You have none of this item left."},
                    {L"$AOZORA_ITEM_AWAY", "This equipment is not in your inventory."},
                    {L"$AOZORA_ITEM_UNCERTAIN", "Cannot identify this item. Remove the favorite and add it again."},
                    {L"$AOZORA_ITEM_UNAVAILABLE", "This favorite is unavailable."}
                };
                std::ifstream file("Data/Interface/Translations/AozoraFavorites_en.txt", std::ios::binary);
                std::uint16_t bom{};
                if (!file.read(reinterpret_cast<char*>(&bom), 2) || bom != 0xfeff) return strings;
                std::wstring line;
                wchar_t ch{};
                while (file.read(reinterpret_cast<char*>(&ch), sizeof(ch))) {
                    if (ch != L'\n') {
                        if (ch != L'\r' && line.size() < 2048) line.push_back(ch);
                        continue;
                    }
                    const auto tab = line.find(L'\t');
                    if (tab != std::wstring::npos && tab + 1 < line.size()) {
                        const auto it = strings.find(line.substr(0, tab));
                        if (it != strings.end()) {
                            char text[1024]{};
                            if (WideCharToMultiByte(CP_UTF8, 0, line.c_str() + tab + 1, -1,
                                    text, sizeof(text), nullptr, nullptr) > 1) it->second = text;
                        }
                    }
                    line.clear();
                }
                return strings;
            }();
            return messages.at(key).c_str();
        }

        void NotifyUnavailable(Archive::Status status)
        {
            const wchar_t* key = L"$AOZORA_ITEM_UNAVAILABLE";
            if (status == Archive::Status::Empty) key = L"$AOZORA_ITEM_EMPTY";
            if (status == Archive::Status::Away) key = L"$AOZORA_ITEM_AWAY";
            if (status == Archive::Status::Uncertain) key = L"$AOZORA_ITEM_UNCERTAIN";
            RE::SendHUDMessage::ShowHUDMessage(HudText(key), nullptr, false, false);
        }

        void ResetStore()
        {
            ++g_generation;
            pendingUses.clear();
            pollQueued = false;
            ++workshopEpoch;
            workshopBefore.clear();
            g_favorites.clear();
            groupedIDs.clear();
            g_index.clear();
            g_fileHashes.clear();
            g_nextAddOrder = 1;
            g_initialized = false;
            ++g_weaponSwitchSerial;
            g_weaponSwitchActive = false;
        }

        std::uint32_t RestoreForm(const StoredFavorite& row, const F4SE::SerializationInterface* io)
        {
            std::uint32_t form = 0;
            if (!row.plugin.empty()) {
                auto* data = RE::TESDataHandler::GetSingleton();
                if (!data) return 0;
                if (auto* file = data->LookupLoadedModByName(row.plugin)) {
                    if (file->GetCompileIndex() >= 0xfe) return 0;
                    form = (static_cast<std::uint32_t>(file->GetCompileIndex()) << 24) | row.local;
                } else if (auto* light = data->LookupLoadedLightModByName(row.plugin)) {
                    if (row.local > 0xfff || light->GetSmallFileCompileIndex() > 0xfff) return 0;
                    form = 0xfe000000u | (static_cast<std::uint32_t>(light->GetSmallFileCompileIndex()) << 12) | row.local;
                }
            } else if ((row.local >> 24) == 0xff) {
                if (auto resolved = io->ResolveFormID(row.local); resolved) form = *resolved;
            }
            auto* object = form ? RE::TESForm::GetFormByID<RE::TESBoundObject>(form) : nullptr;
            return object && TypeFor(object) == row.type ? form : 0;
        }

    }

    void NotifyPipboyAction(bool applied, bool hotkey)
    {
        if (applied && !ReadShowUpdateNotifications()) return;
        const auto* key = !applied ? L"$AOZORA_HUD_INVALID" :
            (hotkey ? L"$AOZORA_HUD_HOTKEY" : L"$AOZORA_HUD_FAVORITES");
        RE::SendHUDMessage::ShowHUDMessage(HudText(key), nullptr, !applied, false);
    }

    void InstallAlchemyActionTraceHook()
    {
        if (g_alchemyActionTraceHookInstalled) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            Log("ALCH_ACTION_TRACE hook pending reason=player-missing");
            return;
        }
        auto* vtableAddress = *reinterpret_cast<std::uintptr_t**>(static_cast<RE::Actor*>(player));
        if (!vtableAddress) {
            Log("ALCH_ACTION_TRACE hook failed reason=vtable-missing");
            return;
        }
        try {
            REL::Relocation<std::uintptr_t> vtable{ reinterpret_cast<std::uintptr_t>(vtableAddress) };
            g_originalDrinkPotion = reinterpret_cast<DrinkPotion_t>(
                vtable.write_vfunc(0x119, DrinkPotionTraceHook));
            g_alchemyActionTraceHookInstalled = g_originalDrinkPotion != nullptr;
            Log(g_alchemyActionTraceHookInstalled ?
                "ALCH_ACTION_TRACE hook installed vfunc=0x119 name=Actor::DrinkPotion" :
                "ALCH_ACTION_TRACE hook failed reason=original-null");
        } catch (...) {
            g_originalDrinkPotion = nullptr;
            Log("ALCH_ACTION_TRACE hook failed reason=exception");
        }
    }

    void InstallAlchemyEquipTraceHook()
    {
        if (g_alchemyEquipTraceHookInstalled) {
            return;
        }
        if (!REX::FModule::IsRuntimeOG()) {
            Log("ALCH_NATIVE_USE_TRACE hook skipped reason=runtime-not-1.10.163");
            return;
        }
        const auto trampolineFree = REL::GetTrampoline().free_size();
        if (trampolineFree < 14) {
            Log("ALCH_NATIVE_USE_TRACE hook skipped reason=trampoline-unavailable free=" +
                std::to_string(trampolineFree));
            return;
        }
        try {
            // The callsite is the exact Pip-Boy preparation call observed in
            // the runtime stack: E1CB59 -> ActorEquipManager::EquipObject.
            // Hooking this callsite keeps unrelated EquipObject calls intact.
            REL::Relocation<std::uintptr_t> callsite{ REL::Offset{ 0xE1CB59 } };
            g_originalAlchemyEquipObject = reinterpret_cast<EquipObject_t>(
                callsite.write_call<5>(AlchemyEquipObjectTraceHook));
            const auto expected = REL::Relocation<std::uintptr_t>{
                RE::ID::ActorEquipManager::EquipObject }.address();
            g_alchemyEquipTraceHookInstalled = g_originalAlchemyEquipObject != nullptr;
            Log("ALCH_NATIVE_USE_TRACE hook " +
                std::string(g_alchemyEquipTraceHookInstalled ? "installed" : "failed") +
                " runtime=1.10.163 callsite=0xE1CB59 target=" +
                FormatAddress(reinterpret_cast<std::uintptr_t>(g_originalAlchemyEquipObject)) +
                " expected=" + FormatAddress(expected));
        } catch (...) {
            g_originalAlchemyEquipObject = nullptr;
            Log("ALCH_NATIVE_USE_TRACE hook failed reason=exception");
        }
    }

    void QueueWorkshopBoundary(bool opening)
    {
        auto* tasks = F4SE::GetTaskInterface();
        if (!tasks) return;
        const auto epoch = workshopEpoch.load();
        tasks->AddTask([opening, epoch] {
            std::lock_guard lock(g_mutex);
            if (epoch != workshopEpoch.load()) return;
            if (opening) {
                workshopBefore = WorkshopRows();
                Log("WORKSHOP begin stacks=" + std::to_string(workshopBefore.size()));
                return;
            }
            if (workshopBefore.empty()) return;
            const auto after = WorkshopRows();
            unsigned changed = 0;
            // Only rebind existing singletons. Split copies require an explicit favorite.
            for (auto& fav : g_favorites) {
                const auto next = Workshop::Successor(workshopBefore, after, fav.formID, fav.instanceKey);
                if (!next || FindExact(fav.formID, next)) continue;
                fav.instanceKey = next;
                InitializeRecord(fav);
                ++changed;
            }
            workshopBefore.clear();
            if (changed) RebuildIndex();
            Log("WORKSHOP end updated=" + std::to_string(changed) +
                " rows=" + std::to_string(g_favorites.size()));
        });
    }

    void InitializeStore()
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
    }

    void RefreshStore()
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
    }

    // Test 1: observe engine IDs independently of the legacy favorite keys.
    // Capture once per actual menu opening, even when there are no favorites.
    void CaptureWeaponIdentity()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->inventoryList) {
            return;
        }
        std::ofstream out("Data/F4SE/Plugins/AozoraFavoritesIdentity.log", std::ios::app);
        if (!out) {
            REX::INFO("[AozoraFavorites] Cannot write identity trace");
            return;
        }
        out << "BEGIN 1.1.0 tick=" << GetTickCount64() << '\n';
        for (auto& item : player->inventoryList->data) {
            if (!item.object || !item.object->Is(RE::ENUM_FORM_ID::kWEAP)) {
                continue;
            }
            std::uint32_t index = 0;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                const auto* uid = stack->extra ? stack->extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                auto name = NameFor(item, index);
                std::replace_if(name.begin(), name.end(), [](char c) {
                    return c == '\r' || c == '\n' || c == '\t';
                }, ' ');
                out << "WEAP form=" << std::hex << item.object->GetFormID()
                    << " fingerprint=" << InstanceKeyForStack(item, index);
                if (uid) {
                    out << " base=" << uid->baseID << " uid=" << uid->uniqueID;
                } else {
                    out << " base=none uid=none";
                }
                out << std::dec << " stack=" << index << " count=" << stack->GetCount()
                    << " equipped=" << stack->IsEquipped() << " name=" << name << '\n';
            }
        }
        std::lock_guard lock(g_mutex);
        for (const auto& row : g_favorites) {
            out << "FAV form=" << std::hex << row.formID << " fingerprint=" << row.instanceKey
                << std::dec << " order=" << row.id << " slot=" << row.hotkeySlot << '\n';
        }
        out << "END\n";
    }

    // Match Fusion's untagged AlchemyGlyph -> GlyphIcon / ClassArt order.
    // This display-only classification must never affect the item's activation.
    static std::string FusionAidKey(RE::TESBoundObject* object)
    {
        const auto* keywords=object->As<RE::BGSKeywordForm>();
        const auto has=[&](const char* k) { return keywords && keywords->HasKeywordString(k); };
        if (!has("ObjectTypeStimpak")) {
            if (has("ObjectTypeAlcohol")) return "fhu:item.type.drink|fhg:glass";
            if (has("ObjectTypeNukaCola") || has("ObjectTypeCaffeinated")) return "fhu:item.type.drink|fhg:bottle";
            if (has("ObjectTypeWater")) return "fhu:item.type.drink|fhg:water";
            if (has("ObjectTypeDrink")) return "fhu:item.type.drink|fhg:bottle";
            if (has("FruitOrVegetable")) return "fhu:item.type.food|fhg:leaf";
            if (has("ObjectTypeFood")) return "fhu:item.type.food|fhg:food";
        }
        return "fhu:item.type.stimpak|fhg:syringe";
    }

    std::vector<FavoriteSnapshotEntry> Snapshot(bool requestIcons)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        std::vector<FavoriteSnapshotEntry> result;
        result.reserve(g_favorites.size());
        const int iconMode = requestIcons ? ReadIconMode() : 1;
        const bool useHud = iconMode == 2 && Fusion::HasHud();
        std::size_t equippedCount = 0;
        const bool debugTable = ReadLogLevel() >= static_cast<int>(LogLevel::Debug);
        std::string trace;
        if (debugTable) trace = "FAVORITES_TABLE rows=" + std::to_string(g_favorites.size());
        for (const auto& stored : g_favorites) {
            auto live = ResolveRecord(stored);
            FavoriteSnapshotEntry entry;
            entry.formID = stored.formID;
            entry.instanceKey = ActionID(stored);
            entry.hotkeySlot = stored.hotkeySlot;
            entry.type = stored.type;
            entry.name = stored.name.empty() ? stored.plugin : stored.name;
            entry.count = live.count;
            entry.status = static_cast<std::uint32_t>(live.status);
            entry.iconCategory = stored.category;
            if (iconMode == 0 || (iconMode == 2 && !useHud)) {
                auto icon = FISIconForName(entry.name);
                if (icon.second.empty() && live.object)
                    icon = FISIconForAutoTag(entry.name, AutoTagSectionForObject(live.object));
                if (icon.second.empty() && live.object) icon = FISIconForObject(live.object);
                entry.iconLibrary = std::move(icon.first);
                entry.iconClass = std::move(icon.second);
            }
            entry.useCount = stored.uses;
            if (live.status == Archive::Status::Ready) {
                entry.equipped = ConfirmEquipped(live.selected);
                if (iconMode == 2 && (useHud || entry.iconClass.empty()) && live.object && live.selected.stack &&
                    (entry.type == "WEAP" || entry.type == "ARMO" || entry.type == "ALCH")) {
                    entry.fusionKey = Fusion::Request(*live.object, live.selected.stack->extra.get());
                    if (entry.type=="ALCH" && useHud && entry.fusionKey.empty()) {
                        entry.fusionKey=FusionAidKey(live.object);
                        entry.iconCategory=entry.fusionKey.starts_with("fhu:item.type.stimpak") ? "Medicine" : "FoodDrink";
                    }
                }
                if (entry.equipped) ++equippedCount;
            }
            if (debugTable) trace += " | id=" + std::to_string(stored.id) + " form=" + std::to_string(stored.formID) +
                " slot=" + std::to_string(stored.hotkeySlot) + " count=" + std::to_string(entry.count) + " uses=" + std::to_string(entry.useCount) +
                " status=" + std::to_string(entry.status);
            result.push_back(std::move(entry));
        }
        if (debugTable) Log(trace);
        static std::size_t lastEquippedCount = static_cast<std::size_t>(-1);
        if (equippedCount != lastEquippedCount) {
            lastEquippedCount = equippedCount;
            Log("SNAPSHOT_EQUIPPED count=" + std::to_string(equippedCount));
        }
        const auto sortMode = ReadAllSortMode();
        std::sort(result.begin(), result.end(), [sortMode](const FavoriteSnapshotEntry& a_lhs,
            const FavoriteSnapshotEntry& a_rhs) {
            if (sortMode == 1 && a_lhs.useCount != a_rhs.useCount) {
                return a_lhs.useCount > a_rhs.useCount;
            }
            if (a_lhs.name != a_rhs.name) {
                return CompareLocalizedNames(a_lhs.name, a_rhs.name) < 0;
            }
            if (a_lhs.formID != a_rhs.formID) {
                return a_lhs.formID < a_rhs.formID;
            }
            return a_lhs.instanceKey < a_rhs.instanceKey;
        });
        return result;
    }

    bool AddFavorite(std::uint32_t a_formID, std::uint64_t a_instanceKey, std::uint32_t a_hotkeySlot)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_formID);
        if (!object || FindExact(a_formID, a_instanceKey) ||
            !FindInventoryStack(object, a_instanceKey).stack) {
            return false;
        }
        if (a_hotkeySlot >= 12) {
            a_hotkeySlot = QUICKKEY_NONE;
        }
        g_index[{ a_formID, a_instanceKey }] = g_favorites.size();
        g_favorites.push_back({ a_formID, a_instanceKey, QUICKKEY_NONE, g_nextAddOrder++ });
        InitializeRecord(g_favorites.back());
        Archive::Bind(g_favorites, g_favorites.back(), a_hotkeySlot, false);
        return true;
    }

    // Same display name does not imply the same group. Keep stack and quantity for the UI.
    std::vector<PipboyMarker> PipboyMarkers()
    {
        std::lock_guard lock(g_mutex);
        std::vector<PipboyMarker> out;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->inventoryList || g_favorites.empty()) return out;
        std::unordered_map<std::uint32_t, bool> wanted;
        for (const auto& favorite : g_favorites) wanted.emplace(favorite.formID, true);
        for (auto& item : player->inventoryList->data) {
            if (!item.object || !wanted.contains(item.object->GetFormID())) continue;
            const auto id = item.object->GetFormID();
            std::unordered_map<std::string, unsigned> counts;
            std::unordered_map<std::uint64_t, unsigned> signatures;
            std::unordered_map<std::uint64_t, std::size_t> merged;
            auto labelKey = [](const std::string& label, std::uint32_t count) {
                return std::to_string(count) + "|" + label;
            };
            const auto start = out.size();
            std::uint32_t index = 0;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                if (stack->GetCount() <= 0) continue;
                auto name = NameFor(item, index);
                if (name.empty()) continue;
                const auto count = static_cast<std::uint32_t>(stack->GetCount());
                ++counts[labelKey(name, count)];
                const auto key = InstanceKeyForStack(item, index);
                ++signatures[key];
                if (const auto* record = FindExact(id, key)) {
                    if (groupedIDs.contains(record->id)) {
                        const auto [pos, first] = merged.emplace(key, out.size());
                        if (!first) {
                            auto& group = out[pos->second];
                            group.count += count;
                            ++counts[labelKey(name, group.count)];
                            continue;
                        }
                    }
                    out.push_back({id, std::move(name), record->hotkeySlot, index, count, false, key});
                }
            }
            for (auto i = start; i < out.size(); ++i) {
                out[i].uniqueLabelCount = counts.at(labelKey(out[i].label, out[i].count)) == 1;
            }
            out.erase(std::remove_if(out.begin() + start, out.end(), [&](const auto& row) {
                return row.signature && signatures.at(row.signature) != 1 && !merged.contains(row.signature);
            }), out.end());
        }
        return out;
    }

    bool ApplyPipboySelection(const PipboyChoice& choice, std::uint32_t slot)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        const auto a_formID = choice.form;
        auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_formID);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!object || !player || !player->inventoryList) return false;
        const bool weapon = object->Is(RE::ENUM_FORM_ID::kWEAP);
        if (!weapon && !object->Is(RE::ENUM_FORM_ID::kARMO) && !object->Is(RE::ENUM_FORM_ID::kALCH))
            return false;
        std::vector<Selection::Stack> live;
        {
            const RE::BSAutoReadLock guard(player->inventoryList->rwLock);
            for (auto& item : player->inventoryList->data) {
                if (item.object != object) continue;
                std::uint32_t index = 0;
                for (auto* p = item.stackData.get(); p; p = p->nextStack.get(), ++index) {
                    if (p->GetCount() <= 0) continue;
                    live.push_back({index, static_cast<std::uint32_t>(p->GetCount()),
                        InstanceKeyForStack(item,index), NameFor(item,index), p->IsEquipped()});
                }
            }
        }
        const bool equipment = weapon || object->Is(RE::ENUM_FORM_ID::kARMO);
        const auto pick = Selection::Resolve(live, choice.indices, choice.label, choice.count,
            equipment, choice.nativeRow);
        Log("ROW_CHECK reason=" + std::string(pick.reason) + " form=" + std::to_string(a_formID) +
            " count=" + std::to_string(pick.count) + " live=" + std::to_string(live.size()) +
            " native=" + std::to_string(choice.nativeRow) + " group=" + std::to_string(pick.group));
        if (!pick || choice.indices.size() != 1 || choice.count > 1) {
            for (const auto& candidate : live) {
                Log("ROW_STACK index=" + std::to_string(candidate.index) +
                    " count=" + std::to_string(candidate.count) + " equipped=" + std::to_string(candidate.equipped) +
                    " signature=" + std::to_string(candidate.key) + " name=" + candidate.name);
            }
        }
        if (!pick) return false;
        const auto instanceKey = pick.key;
        auto* target = FindExact(a_formID, instanceKey);
        if (slot == QUICKKEY_NONE && target) {
            groupedIDs.erase(target->id);
            Log("PIP_STORE removed=1");
            g_favorites.erase(g_favorites.begin() + (target - g_favorites.data()));
            RebuildIndex();
            return true;
        }
        if (slot != QUICKKEY_NONE && slot >= 12) return false;
        if (!target) {
            g_index[{ a_formID, instanceKey }] = g_favorites.size();
            g_favorites.push_back({ a_formID, instanceKey, QUICKKEY_NONE, g_nextAddOrder++ });
            target = &g_favorites.back();
            if (pick.group) groupedIDs.insert(target->id);
            InitializeRecord(*target);
        } else if (pick.group) {
            groupedIDs.insert(target->id);
        }
        Archive::Bind(g_favorites, *target, slot, false);
        Log("PIP_STORE saved=1 total=" + std::to_string(g_favorites.size()));
        return true;
    }

    bool RemoveFavorite(std::uint32_t a_formID, std::uint64_t a_instanceKey)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        auto* target = FindRecord(a_formID, a_instanceKey);
        if (!target) {
            return false;
        }
        groupedIDs.erase(target->id);
        g_favorites.erase(g_favorites.begin() + (target - g_favorites.data()));
        RebuildIndex();
        return true;
    }

    bool AssignHotkey(std::uint32_t a_formID, std::uint64_t a_instanceKey, std::uint32_t a_hotkeySlot)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        if (a_hotkeySlot >= 12) {
            return false;
        }
        auto* target = FindRecord(a_formID, a_instanceKey);
        if (!target) {
            return false;
        }
        Archive::Bind(g_favorites, *target, a_hotkeySlot, true);
        return true;
    }

    bool ExecuteFavoriteAction(
        std::uint32_t a_formID,
        std::uint64_t a_instanceKey,
        std::string_view a_source)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        auto* stored = FindRecord(a_formID, a_instanceKey);
        if (!stored) return false;
        const auto live = ResolveRecord(*stored);
        if (live.status != Archive::Status::Ready) {
            NotifyUnavailable(live.status);
            Log("UNAVAILABLE id=" + std::to_string(stored->id) + " status=" +
                std::to_string(static_cast<unsigned>(live.status)) + " source=" + std::string(a_source));
            return false;
        }
        auto* object = live.object;
        const auto selected = live.selected;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return false;
        const auto inventoryCount = InventoryCountForForm(object);
        const bool isEquipment = object->Is(RE::ENUM_FORM_ID::kWEAP) ||
            object->Is(RE::ENUM_FORM_ID::kARMO);
        const bool beforeEquipped = isEquipment ?
            IsTargetEquipped(a_formID, stored->instanceKey) : false;
        const bool beforeDrawn = object->Is(RE::ENUM_FORM_ID::kWEAP) ?
            IsWeaponDrawnOrSheathing(player) : false;
        const std::string formType = object->Is(RE::ENUM_FORM_ID::kWEAP) ? "WEAP" :
            (object->Is(RE::ENUM_FORM_ID::kARMO) ? "ARMO" :
                (object->Is(RE::ENUM_FORM_ID::kALCH) ? "ALCH" : "OTHER"));

        if (object->Is(RE::ENUM_FORM_ID::kWEAP)) {
            const std::string action = beforeEquipped ? "UnequipWeapon" : "EquipWeapon";
            Log("FAVORITE_ACTION source=" + std::string(a_source) +
                " form=" + std::to_string(a_formID) +
                " instanceKey=" + std::to_string(stored->instanceKey) +
                " formType=" + formType +
                " action=" + action +
                " beforeEquipped=" + std::to_string(beforeEquipped ? 1 : 0) +
                " beforeDrawn=" + std::to_string(beforeDrawn ? 1 : 0) +
                " inventoryCount=" + std::to_string(inventoryCount));
            if (StartWeaponSwitch(a_formID, stored->instanceKey)) {
                PlayFavoriteActionFeedback(action);
                Log("FAVORITE_ACTION accepted=1 form=" + std::to_string(a_formID) +
                    " action=" + action);
                return true;
            }
            Log("FAVORITE_ACTION accepted=0 form=" + std::to_string(a_formID) +
                " action=" + action);
            return false;
        }

        if (object->Is(RE::ENUM_FORM_ID::kARMO)) {
            const std::string action = beforeEquipped ? "UnequipArmor" : "EquipArmor";
            Log("FAVORITE_ACTION source=" + std::string(a_source) +
                " form=" + std::to_string(a_formID) +
                " instanceKey=" + std::to_string(stored->instanceKey) +
                " formType=" + formType +
                " action=" + action +
                " beforeEquipped=" + std::to_string(beforeEquipped ? 1 : 0) +
                " inventoryCount=" + std::to_string(inventoryCount));
            auto* equipManager = RE::ActorEquipManager::GetSingleton();
            if (!equipManager) {
                Log("FAVORITE_ACTION accepted=0 form=" + std::to_string(a_formID) +
                    " action=" + action + " reason=equip-manager-missing");
                return false;
            }
            RE::BGSObjectInstance instance(object, selected.item->GetInstanceData(selected.stackID));
            const bool rawResult = beforeEquipped ?
                equipManager->UnequipObject(player, &instance, 1, nullptr, selected.stackID,
                    false, true, true, true, nullptr) :
                equipManager->EquipObject(player, instance, selected.stackID, 1, nullptr,
                    false, true, true, true, false);
            Log("FAVORITE_ACTION accepted=1 form=" + std::to_string(a_formID) +
                " action=" + action +
                " rawResult=" + std::to_string(rawResult ? 1 : 0));
            PlayFavoriteActionFeedback(action);
            ScheduleArmorActionVerification(
                a_formID, stored->instanceKey, !beforeEquipped, rawResult, 0);
            return true;
        }

        if (object->Is(RE::ENUM_FORM_ID::kALCH)) {
            auto* alchemy = object->As<RE::AlchemyItem>();
            if (!alchemy) {
                Log("FAVORITE_ACTION source=" + std::string(a_source) +
                    " form=" + std::to_string(a_formID) +
                    " formType=ALCH action=Unsupported accepted=0 reason=alchemy-cast-failed");
                return false;
            }
            Log("FAVORITE_ACTION source=" + std::string(a_source) +
                " form=" + std::to_string(a_formID) +
                " instanceKey=" + std::to_string(stored->instanceKey) +
                " formType=ALCH action=ConsumeAlchemy beforeEquipped=0 inventoryCount=" +
                std::to_string(inventoryCount));
            Log("ALCH_ACTION_BEGIN form=" + std::to_string(a_formID) +
                " source=" + std::string(a_source) +
                " method=ActorEquipManager::EquipObject stackID=" + std::to_string(selected.stackID));
            auto* equipManager = RE::ActorEquipManager::GetSingleton();
            bool rawResult = false;
            if (equipManager) {
                ObserveUse(a_formID, inventoryCount);
                pendingUses[a_formID].submit(ActionID(*stored), inventoryCount, GetTickCount64());
                RE::BGSObjectInstance instance(object, selected.item->GetInstanceData(selected.stackID));
                Log("ALCH_EQUIP_OBJECT_BEGIN formID=" + std::to_string(a_formID) +
                    " stackID=" + std::to_string(selected.stackID) +
                    " number=1 equipSlot=0 queueEquip=0 forceEquip=0 playSounds=1"
                    " applyNow=0 locked=0");
                const bool previousAlchemyContext = g_aozoraAlchemyCall;
                g_aozoraAlchemyCall = true;
                rawResult = equipManager->EquipObject(
                    player, instance, selected.stackID, 1, nullptr,
                    false, false, true, false, false);
                g_aozoraAlchemyCall = previousAlchemyContext;
                Log("ALCH_EQUIP_OBJECT_END formID=" + std::to_string(a_formID) +
                    " result=" + std::to_string(rawResult ? 1 : 0));
            } else {
                Log("ALCH_EQUIP_OBJECT_END formID=" + std::to_string(a_formID) +
                    " result=0 reason=equip-manager-missing");
            }

            // Animated item mods may defer consumption after rejecting the native use.
            // Observe quantity separately. Never submit a second DrinkPotion request.
            Log("FAVORITE_ACTION accepted=" + std::to_string(rawResult ? 1 : 0) +
                " form=" + std::to_string(a_formID) +
                " action=ConsumeAlchemy rawResult=" + std::to_string(rawResult ? 1 : 0));
            if (equipManager && player->inventoryList) ObserveUse(a_formID, InventoryCountForForm(object));
            ScheduleUsePoll();
            return rawResult;
        }

        Log("FAVORITE_ACTION source=" + std::string(a_source) +
            " form=" + std::to_string(a_formID) +
            " instanceKey=" + std::to_string(stored->instanceKey) +
            " formType=" + formType +
            " action=Unsupported beforeEquipped=0 inventoryCount=" +
            std::to_string(inventoryCount) + " accepted=0");
        return false;
    }

    bool ActivateFavorite(std::uint32_t a_formID, std::uint64_t a_instanceKey)
    {
        return ExecuteFavoriteAction(a_formID, a_instanceKey, "menu");
    }

    bool HasHotkeySlot(std::uint32_t a_hotkeySlot)
    {
        std::lock_guard lock(g_mutex);
        EnsureInitialized();
        return a_hotkeySlot < 12 && std::any_of(g_favorites.begin(), g_favorites.end(),
            [a_hotkeySlot](const StoredFavorite& a_entry) {
                return a_entry.hotkeySlot == a_hotkeySlot;
            });
    }

    bool ActivateHotkeySlot(std::uint32_t a_hotkeySlot)
    {
        std::uint32_t formID = 0;
        std::uint64_t instanceKey = 0;
        {
            std::lock_guard lock(g_mutex);
            EnsureInitialized();
            if (a_hotkeySlot >= 12) {
                return false;
            }
            for (const auto& entry : g_favorites) {
                if (entry.hotkeySlot == a_hotkeySlot) {
                    formID = entry.formID;
                    instanceKey = ActionID(entry);
                    break;
                }
            }
        }
        return instanceKey != 0 && ExecuteFavoriteAction(formID, instanceKey, "hotkey");
    }

    void Save(const F4SE::SerializationInterface* io)
    {
        if (!io) return;
        std::lock_guard lock(g_mutex);
        if (!pendingUses.empty()) SamplePendingUses();
        // Supplemental metadata precedes AF12; its absence leaves strict singleton semantics.
        if (!groupedIDs.empty()) {
            const std::vector<std::uint32_t> ids(groupedIDs.begin(), groupedIDs.end());
            if (!io->WriteRecord(GROUP_RECORD, 1, ids.data(),
                    static_cast<std::uint32_t>(ids.size() * sizeof(std::uint32_t))))
                Log("GROUP_SAVE failed");
        }
        Archive::Buffer bytes;
        if (!Archive::Encode(g_favorites, g_nextAddOrder, bytes) ||
            !io->WriteRecord(FAVORITES_RECORD, Archive::version, bytes.data(), static_cast<std::uint32_t>(bytes.size()))) {
            Log("STORE12 failed to save favorites");
            return;
        }
        Log("STORE12 saved rows=" + std::to_string(g_favorites.size()));
    }

    void Load(const F4SE::SerializationInterface* io)
    {
        std::lock_guard lock(g_mutex);
        ResetStore();
        if (!io) return;
        std::uint32_t type{}, version{}, length{};
        std::unordered_set<std::uint32_t> groups;
        while (io->GetNextRecordInfo(type, version, length)) {
            if (type == GROUP_RECORD && version == 1 && length && length <= Archive::maxBytes / 9 &&
                length % sizeof(std::uint32_t) == 0) {
                std::vector<std::uint32_t> ids(length / sizeof(std::uint32_t));
                if (io->ReadRecordData(ids.data(), length) == length) groups.insert(ids.begin(), ids.end());
                continue;
            }
            // 1.0.x and Test 1-11 used different record types. No import.
            if (type != FAVORITES_RECORD) continue;
            if (version != Archive::version || length < 8 || length > Archive::maxBytes) {
                Log("STORE12 rejected version or length");
                continue;
            }
            Archive::Buffer bytes(length);
            if (io->ReadRecordData(bytes.data(), length) != length ||
                !Archive::Decode(bytes, g_nextAddOrder, g_favorites)) {
                Log("STORE12 rejected damaged record");
                continue;
            }
            unsigned missing = 0;
            for (auto& row : g_favorites) {
                if ((row.type == "WEAP" || row.type == "ARMO") && groups.contains(row.id)) groupedIDs.insert(row.id);
                row.formID = RestoreForm(row, io);
                if (row.formID && row.plugin.empty()) row.local = row.formID;
                if (!row.formID) ++missing;
            }
            RebuildIndex();
            Log("STORE12 loaded rows=" + std::to_string(g_favorites.size()) +
                " missing=" + std::to_string(missing));
            return;
        }
        Log("STORE12 no compatible table; starting empty");
    }

    void Revert(const F4SE::SerializationInterface*)
    {
        std::lock_guard lock(g_mutex);
        ResetStore();
    }
}
