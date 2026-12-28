// Test 8: separate observer. No input handler, data writes, Papyrus, serialization or hooks.
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_set>
#include "F4SE/F4SE.h"
#include "RE/Fallout.h"
#include "RE/B/BGSInventoryList.h"
#include "RE/B/BGSObjectInstanceExtra.h"
#include "RE/E/ExtraFavorite.h"
#include "RE/E/ExtraUniqueID.h"
#include "RE/P/PipboyDataManager.h"
#include "RE/P/PipboyArray.h"
#include "RE/P/PipboyMenu.h"
#include "RE/M/MenuOpenCloseEvent.h"
#include "RE/U/UI.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#define PROBE_EXPORT extern "C" [[maybe_unused]] __declspec(dllexport)

namespace {
    using Message = F4SE::MessagingInterface;
    using Forms = std::unordered_set<std::uint32_t>;
    std::atomic_uint32_t epoch{1}, pipSession{0}, sequence{0};
    std::atomic_bool loading{false};
    std::mutex writer;
    const auto session = GetTickCount64();

    void Write(const std::string& text)
    {
        const bool b = GetModuleHandleW(L"AozoraFavoritesSWF.dll") != nullptr;
        std::lock_guard guard(writer);
        std::ofstream out(b ? "Data/F4SE/Plugins/AozoraStackProbe_B.log" :
                              "Data/F4SE/Plugins/AozoraStackProbe_A.log", std::ios::app);
        if (out) out << "TEST8 group=" << (b ? 'B' : 'A') << " session=" << session
                     << " tick=" << GetTickCount64() << ' ' << text << '\n';
        else REX::INFO("AozoraStackProbe: cannot write observation log");
    }

    // Process-local equality hints. Neither address nor stack index is persistent identity.
    std::uint64_t Token(const void* p)
    {
        if (!p) return 0;
        auto n = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(p)) ^ session;
        n = (n ^ (n >> 30)) * 0xbf58476d1ce4e5b9ULL;
        return (n ^ (n >> 27)) * 0x94d049bb133111ebULL;
    }

    std::string Clean(const char* raw)
    {
        std::string name = raw ? raw : "";
        for (auto& ch : name) if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
        return name;
    }

    // Main game task. Only copied IDs cross the boundary to the UI task.
    Forms Inventory(const std::string& reason, std::uint32_t id, std::uint32_t world)
    {
        Forms forms;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* list = player ? player->inventoryList : nullptr;
        if (!list) {
            Write("SKIP no-inventory " + reason);
            return forms;
        }
        std::ostringstream out;
        out << "BEGIN sample=" << id << " world=" << world << " reason=" << reason << '\n';
        unsigned rows = 0;
        {
            const RE::BSAutoReadLock lock(list->rwLock);
            for (auto& item : list->data) {
                if (!item.object || !item.object->Is(RE::ENUM_FORM_ID::kWEAP)) continue;
                const auto form = item.object->GetFormID();
                forms.insert(form);
                std::uint32_t index = 0;
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                    auto* extra = stack->extra.get();
                    const auto* fav = extra ? extra->GetByType<RE::ExtraFavorite>() : nullptr;
                    const auto* uid = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                    const auto* mods = extra ? extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
                    out << "WEAP form=" << std::hex << form << " stackToken=" << Token(stack)
                        << " extraToken=" << Token(extra) << " favToken=" << Token(fav)
                        << std::dec << " index=" << index << " count=" << stack->GetCount()
                        << " equipped=" << stack->IsEquipped() << " favorite=";
                    if (fav) out << static_cast<int>(fav->quickkeyIndex);
                    else out << "none";
                    if (uid) out << " uid=" << uid->uniqueID << " base=" << std::hex << uid->baseID;
                    else out << " uid=none base=none";
                    out << " mods=[";
                    if (mods && mods->values) {
                        for (const auto& m : mods->GetIndexData()) {
                            out << std::hex << m.objectID << ':' << std::dec << +m.index << ':'
                                << +m.rank << ':' << +m.disabled << ',';
                        }
                    }
                    out << std::dec << "] name=" << Clean(extra ? item.GetDisplayFullName(extra) :
                        item.GetDisplayFullName(index)) << '\n';
                    ++rows;
                }
            }
        }
        out << "END sample=" << id << " rows=" << rows;
        Write(out.str());
        return forms;
    }

    // CommonLibF4 models the uint32 payload but not its signed counterpart.
    // The AE Pip-Boy exposes formID and favorite as kInt32. Preserve the raw bits.
    bool Number(RE::PipboyValue* value, std::uint32_t& result)
    {
        if (!value) return false;
        const auto type = value->GetType();
        if (type != RE::PipboyValue::kUint32 && type != RE::PipboyValue::kInt32) return false;
        static_assert(sizeof(RE::PipboyValue) == 0x18);
        static_assert(offsetof(RE::PipboyPrimitiveValue<std::uint32_t>, m_value) == sizeof(RE::PipboyValue));
        std::memcpy(&result, reinterpret_cast<const std::byte*>(value) + sizeof(RE::PipboyValue), sizeof(result));
        return true;
    }

    void PipRows(const Forms& weapons, std::uint32_t id)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || !ui->GetMenuOpen<RE::PipboyMenu>()) return;
        auto menu = ui->GetMenu<RE::PipboyMenu>();
        auto* manager = RE::PipboyDataManager::GetSingleton();
        if (!menu || !manager) return;
        std::ostringstream out;
        out << "PIP sample=" << id;
        using Value = Scaleform::GFx::Value;
        Value page, list, selected;
        if (menu->menuObj.IsObject() && menu->menuObj.GetMember("CurrentPage", &page) && page.IsObject() &&
            page.GetMember("List_mc", &list) && list.IsObject() &&
            list.GetMember("selectedEntry", &selected) && selected.IsObject()) {
            for (const char* key : {"nodeID", "formID", "HandleID", "favorite", "text"}) {
                Value v;
                if (!selected.GetMember(key, &v)) continue;
                if (v.IsUInt()) out << ' ' << key << '=' << v.GetUInt();
                else if (v.IsInt()) out << ' ' << key << '=' << v.GetInt();
                else if (v.IsNumber()) out << ' ' << key << '=' << std::fixed << v.GetNumber();
                else if (v.IsString()) out << ' ' << key << '=' << Clean(v.GetString());
            }
        } else out << " selection=unavailable";
        out << '\n';
        std::uint32_t ordinal = 0, rows = 0, unknown = 0;
        for (auto* row : manager->inventoryData.sortedItems) {
            const auto index = ordinal++;
            if (!row) continue;
            auto get = [&](const char* key) {
                return row->GetMember<RE::PipboyValue*>(RE::BSFixedString(key));
            };
            std::uint32_t form = 0, number = 0;
            if (!Number(get("formID"), form)) { ++unknown; continue; }
            if (!weapons.contains(form)) continue;
            out << "ROW sorted=" << index << " node=" << row->m_id << " form=" << std::hex << form << std::dec;
            for (const char* key : {"HandleID", "count", "equipState", "favorite"}) {
                out << ' ' << key << '=';
                if (!Number(get(key), number)) out << '?';
                else if (std::string_view(key) == "favorite") out << static_cast<std::int32_t>(number);
                else out << number;
            }
            auto* raw = get("StackID");
            out << " StackID=";
            if (raw && raw->GetType() == RE::PipboyValue::kArray) {
                out << '[';
                bool first = true;
                for (auto* element : static_cast<RE::PipboyArray*>(raw)->elements) {
                    if (!first) out << ',';
                    first = false;
                    if (Number(element, number)) out << number;
                    else out << '?';
                }
                out << ']';
            } else out << '?';
            ++rows;
            out << '\n';
        }
        out << "PIP_END sample=" << id << " weaponRows=" << rows << " unknownForm=" << unknown;
        Write(out.str());
    }

    void QueueSample(std::string reason, bool includeUI = false)
    {
        auto* tasks = F4SE::GetTaskInterface();
        if (!tasks || loading) return;
        const auto world = epoch.load();
        const auto visit = pipSession.load();
        tasks->AddTask([reason = std::move(reason), world, visit, includeUI, tasks] {
            if (world != epoch || loading) return;
            const auto id = ++sequence;
            auto forms = Inventory(reason, id, world);
            if (!includeUI || forms.empty()) return;
            // One delay per visit. The worker never reads a game object or retains a menu pointer.
            std::thread([forms = std::move(forms), id, world, visit, tasks] {
                std::this_thread::sleep_for(std::chrono::milliseconds(2500));
                if (world != epoch || visit != pipSession || loading) return;
                tasks->AddUITask([forms, id, world, visit] {
                    if (world == epoch && visit == pipSession && !loading) PipRows(forms, id);
                });
            }).detach();
        });
    }

    class Menus final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            const std::string_view name = event.menuName.c_str();
            const bool pip = name == "PipboyMenu";
            if (pip) ++pipSession;
            if (pip || name == "ExamineMenu" || name == "WorkshopMenu" ||
                name == "ContainerMenu" || name == "AozoraFavoritesMenu" || name == "FavoritesMenu") {
                QueueSample(std::string(name) + (event.opening ? ".open" : ".close"), pip && event.opening);
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    } menus;

    void Receive(Message::Message* msg)
    {
        if (!msg) return;
        if (msg->type == Message::kPreLoadGame) {
            loading = true;
            ++epoch;
            ++pipSession;
            return;
        }
        if (msg->type == Message::kGameDataReady || msg->type == Message::kGameLoaded ||
            msg->type == Message::kPostLoadGame || msg->type == Message::kNewGame) {
            static bool registered = false;
            if (auto* ui = RE::UI::GetSingleton(); ui && !registered) {
                ui->RegisterSink<RE::MenuOpenCloseEvent>(&menus);
                registered = true;
                Write("READY build=1.1.0-Test8 mode=read-only");
            }
        }
        if (msg->type == Message::kPostLoadGame || msg->type == Message::kNewGame) {
            ++epoch;
            loading = false;
            QueueSample(msg->type == Message::kPostLoadGame ? "loaded" : "new-game");
        } else if (msg->type == Message::kPostSaveGame) QueueSample("saved");
    }
}

PROBE_EXPORT F4SE::PluginVersionData F4SEPlugin_Version = []() noexcept {
    F4SE::PluginVersionData version{};
    version.PluginVersion({ 1, 1, 0, 8 });
    version.PluginName("AozoraStackProbe");
    version.AuthorName("Aozora");
    version.UsesAddressLibrary(true);
    version.UsesAddressLibraryNG(true);
    version.UsesSigScanning(false);
    version.IsLayoutDependent(true);
    version.IsLayoutDependentNG(true);
    version.HasNoStructUse(false);
    version.CompatibleVersions({
        F4SE::RUNTIME_1_10_163,
        F4SE::RUNTIME_1_11_240
    });
    return version;
}();

PROBE_EXPORT bool F4SEAPI F4SEPlugin_Query(
    const F4SE::QueryInterface* a_interface, F4SE::PluginInfo* a_info)
{
    if (!a_interface || !a_info) {
        return false;
    }
    a_info->infoVersion = F4SE::PluginInfo::kVersion;
    a_info->name = "AozoraStackProbe";
    a_info->version = 1;
    const auto runtime = a_interface->RuntimeVersion();
    return !a_interface->IsEditor() &&
        (runtime == F4SE::RUNTIME_1_10_163 ||
            runtime == F4SE::RUNTIME_1_11_240);
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* api)
{
    if (!api || api->IsEditor()) return false;
    const auto runtime = api->RuntimeVersion();
    if (runtime != F4SE::RUNTIME_1_10_163 && runtime != F4SE::RUNTIME_1_11_240) return false;
    F4SE::Init(api, F4SE::InitInfo{});
    auto* bus = F4SE::GetMessagingInterface();
    return bus && bus->RegisterListener(Receive);
}
