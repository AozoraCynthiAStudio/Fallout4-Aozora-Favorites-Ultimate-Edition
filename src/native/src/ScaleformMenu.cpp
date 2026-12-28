#include "Aozora/FusionIcons.h"
#include "Aozora/ScaleformMenu.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <unordered_map>

#include "F4SE/F4SE.h"
#include "Scaleform/G/GFx_ASMovieRootBase.h"
#include "RE/B/BSScaleformManager.h"
#include "RE/B/BSTimer.h"
#include "RE/B/BS_BUTTON_CODE.h"
#include "RE/B/ButtonEvent.h"
#include "RE/F/FavoritesManager.h"
#include "RE/Fallout.h"
#include "RE/M/Main.h"
#include "RE/M/MenuTopicManager.h"
#include "RE/C/ControlMap.h"
#include "RE/P/PlayerCamera.h"
#include "RE/M/MenuControls.h"
#include "RE/M/MenuOpenCloseEvent.h"
#include "RE/I/INPUT_EVENT_TYPE.h"
#include "RE/P/PlayerControls.h"
#include "RE/P/PlayerInputHandler.h"
#include "RE/P/PipboyDataManager.h"
#include "RE/P/PipboyArray.h"
#include <cstring>
#include "RE/P/PipboyPrimitiveValue.h"
#include "RE/P/PipboyMenu.h"
#include "RE/T/ThumbstickEvent.h"
#include "RE/U/UI.h"
#include "RE/U/UIMessageQueue.h"
#include "RE/U/UI_MENU_FLAGS.h"
#include "RE/U/UI_MESSAGE_TYPE.h"
#include "Aozora/Settings.h"
#include "Aozora/ShortcutModifiers.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "RE/U/UIUtils.h"
#include <windows.h>
#pragma comment(lib, "User32.lib")

namespace Aozora::SWF
{
    namespace
    {
        using FunctionParams = Scaleform::GFx::FunctionHandler::Params;
        using PipboyButtonEvent_t = void (*)(RE::BSInputEventUser*, const RE::ButtonEvent*);
        PipboyButtonEvent_t g_originalPipboyButtonEvent{ nullptr };
        bool g_pipboyHookInstalled{ false };
        FavoritesMenu* g_menu{ nullptr };
        std::uint64_t g_menuSessionCounter{ 0 };
        std::uint32_t g_lastCategoryIndex{ 0 };
        bool g_registered{ false };
        bool g_favoritesHookInstalled{ false };
        std::atomic_bool g_inputRegistrationStarted{ false };
        std::atomic_bool g_menuInputRegistered{ false };
        std::atomic_bool g_playerInputRegistered{ false };
        std::atomic_bool g_closeQueued{ false };
        std::atomic_uint64_t actionRevision{0};
        std::atomic_bool g_customOpenRequested{ false };
        bool g_vanillaMenuSinkRegistered{ false };
        constexpr std::array<std::string_view, 5> MASCOT_SERIES_NAMES{
            "Chat", "Snack", "Mechanic", "Explorer", "Groom" };
        using FavoritesShouldHandleEvent_t = bool (*)(RE::BSInputEventUser*, const RE::InputEvent*);
        FavoritesShouldHandleEvent_t g_originalFavoritesShouldHandleEvent{ nullptr };
        RE::PlayerInputHandler* g_playerInputHandler{ nullptr };
        using InputProcessing_t = void (*)(RE::BSInputEventReceiver*, const RE::InputEvent*);
        InputProcessing_t g_originalMenuInputProcessing{ nullptr };
        InputProcessing_t g_originalPlayerInputProcessing{ nullptr };
        bool g_exclusiveInputHookInstalled{ false };
        std::unordered_set<std::uint64_t> g_exclusiveButtons;

        class DirectNativeFunctionHandler final : public Scaleform::GFx::FunctionHandler
        {
        public:
            void Call(const Params& a_params) override
            {
                if (g_menu) {
                    g_menu->Call(a_params);
                }
            }
        };

        std::uint64_t ParamUInt64(const FunctionParams& a_params, std::uint32_t a_index)
        {
            if (!a_params.args || a_index >= a_params.argCount) {
                return 0;
            }
            const auto& value = a_params.args[a_index];
            if (value.IsString()) {
                const char* text = value.GetString();
                if (!text || !text[0]) {
                    return 0;
                }
                std::uint64_t parsed = 0;
                const auto* first = text;
                const auto* last = text + std::char_traits<char>::length(text);
                if (last - first > 2 && first[0] == '0' && (first[1] == 'x' || first[1] == 'X')) {
                    first += 2;
                }
                std::from_chars(first, last, parsed, 16);
                return parsed;
            }
            if (value.IsUInt()) {
                return value.GetUInt();
            }
            if (value.IsInt()) {
                return value.GetInt() >= 0 ? static_cast<std::uint64_t>(value.GetInt()) : 0;
            }
            if (value.IsNumber()) {
                return value.GetNumber() >= 0.0 ? static_cast<std::uint64_t>(value.GetNumber()) : 0;
            }
            return 0;
        }

        std::uint32_t ParamUInt32(const FunctionParams& a_params, std::uint32_t a_index)
        {
            return static_cast<std::uint32_t>(ParamUInt64(a_params, a_index));
        }

        std::string ParamString(const FunctionParams& a_params, std::uint32_t a_index)
        {
            if (!a_params.args || a_index >= a_params.argCount || !a_params.args[a_index].IsString() ||
                !a_params.args[a_index].GetString()) {
                return {};
            }
            return a_params.args[a_index].GetString();
        }

        void Log(std::string_view a_message);
        std::uint32_t HotkeySlotForCode(RE::BS_BUTTON_CODE a_code);
        bool IsDPadDirection(const RE::InputEvent* a_event);

        ShortcutModifiers g_shortcutModifiers;

        bool ModifiedShortcut(const RE::ButtonEvent* button)
        {
            return button && button->device == RE::INPUT_DEVICE::kKeyboard &&
                g_shortcutModifiers.Modified(button->idCode);
        }

        bool IsPipboyOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && ui->GetMenuOpen(RE::BSFixedString("PipboyMenu"));
        }

        bool IsPipboyInventoryContext()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || !ui->GetMenuOpen<RE::PipboyMenu>()) {
                return false;
            }
            auto pipboy = ui->GetMenu<RE::PipboyMenu>();
            if (!pipboy || !pipboy->inventoryMenuObj.menuObj ||
                !pipboy->inventoryMenuObj.menuObj->IsObject() ||
                ui->GetMenuOpen(RE::BSFixedString("Console")) ||
                ui->GetMenuOpen(RE::BSFixedString("MessageBoxMenu"))) return false;
            Scaleform::GFx::Value visible;
            return !pipboy->inventoryMenuObj.menuObj->GetMember("visible", &visible) ||
                !visible.IsBoolean() || visible.GetBoolean();
        }

        bool GfxValueToUInt(const Scaleform::GFx::Value& a_value, std::uint32_t& a_result)
        {
            if (a_value.IsUInt()) {
                a_result = a_value.GetUInt();
                return true;
            }
            if (a_value.IsInt() && a_value.GetInt() >= 0) {
                a_result = static_cast<std::uint32_t>(a_value.GetInt());
                return true;
            }
            if (a_value.IsNumber() && a_value.GetNumber() >= 0.0) {
                a_result = static_cast<std::uint32_t>(a_value.GetNumber());
                return true;
            }
            if (a_value.IsString() && a_value.GetString()) {
                const std::string text(a_value.GetString());
                try {
                    a_result = static_cast<std::uint32_t>(std::stoul(text, nullptr, 0));
                    return true;
                } catch (...) {
                    try {
                        a_result = static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
                        return true;
                    } catch (...) {
                        return false;
                    }
                }
            }
            return false;
        }

        std::uint32_t FormIDFromGfxEntry(const Scaleform::GFx::Value& a_entry, int a_depth = 0)
        {
            if (!a_entry.IsObject() || a_depth > 3) {
                return 0;
            }
            for (const auto* memberName : { "formID", "FormID", "formId" }) {
                Scaleform::GFx::Value member;
                std::uint32_t formID = 0;
                if (a_entry.GetMember(memberName, &member) &&
                    GfxValueToUInt(member, formID) && RE::TESForm::GetFormByID(formID)) {
                    return formID;
                }
            }
            for (const auto* memberName : {
                     "data", "item", "entry", "invItem", "entryObject", "object", "itemObj",
                     "itemData", "dataObj", "baseForm", "baseObject", "form", "value", "_value",
                     "linkedObject" }) {
                Scaleform::GFx::Value nested;
                if (a_entry.GetMember(memberName, &nested)) {
                    if (const auto formID = FormIDFromGfxEntry(nested, a_depth + 1); formID != 0) {
                        return formID;
                    }
                }
            }
            return 0;
        }

        bool StackIDFromGfxEntry(
            const Scaleform::GFx::Value& a_entry,
            std::uint32_t& a_stackID,
            int a_depth = 0)
        {
            if (!a_entry.IsObject() || a_depth > 3) {
                return false;
            }
            // These are stack indexes used by Pip-Boy list entries. Do not
            // treat the row's general index as a stack ID: rows from other
            // forms would otherwise select a different weapon instance.
            for (const auto* memberName : { "stackID", "stackId", "stackIndex", "_stackID", "_stackIndex" }) {
                Scaleform::GFx::Value member;
                if (a_entry.GetMember(memberName, &member) && GfxValueToUInt(member, a_stackID)) {
                    return true;
                }
            }
            for (const auto* memberName : {
                     "data", "item", "entry", "invItem", "entryObject", "object", "itemObj",
                     "itemData", "dataObj", "stackData" }) {
                Scaleform::GFx::Value nested;
                if (a_entry.GetMember(memberName, &nested) &&
                    StackIDFromGfxEntry(nested, a_stackID, a_depth + 1)) {
                    return true;
                }
            }
            return false;
        }

        bool SelectedIndexFromGfxObject(
            const Scaleform::GFx::Value& a_object,
            std::uint32_t& a_selectedIndex)
        {
            if (!a_object.IsObject()) {
                return false;
            }
            for (const auto* memberName : { "selectedIndex", "iSelectedIndex", "_selectedIndex" }) {
                Scaleform::GFx::Value member;
                if (a_object.GetMember(memberName, &member) &&
                    GfxValueToUInt(member, a_selectedIndex)) {
                    return true;
                }
            }
            return false;
        }

        bool SelectedIndexFromGfxContainer(
            const Scaleform::GFx::Value& a_object,
            std::uint32_t& a_selectedIndex,
            std::uint32_t a_depth = 0)
        {
            if (!a_object.IsObject() || a_depth > 3) {
                return false;
            }
            if (SelectedIndexFromGfxObject(a_object, a_selectedIndex)) {
                return true;
            }
            for (const auto* memberName : {
                     "CurrentPage", "List_mc", "ItemList_mc", "itemList", "itemlist",
                     "InventoryList_mc", "InventoryList", "InvList", "scrollList", "List" }) {
                Scaleform::GFx::Value nested;
                if (a_object.GetMember(memberName, &nested) && nested.IsObject() &&
                    SelectedIndexFromGfxContainer(nested, a_selectedIndex, a_depth + 1)) {
                    return true;
                }
            }
            return false;
        }

        // Read the displayed list, not a presumed index into the unfiltered inventory.
        using RowValue = Scaleform::GFx::Value;
        bool ReadLiveRow(const Scaleform::GFx::Value& list, std::uint32_t index,
            std::uint32_t& form, std::uint32_t& stack, std::string& label, std::uint32_t* node, std::uint32_t* count)
        {
            using Value = Scaleform::GFx::Value;
            if (!list.IsObject()) return false;
            std::uint32_t current = 0;
            const bool indexed = SelectedIndexFromGfxObject(list, current);
            if (indexed && index != 0xFFFFFFFFu && current != index) return false;
            auto read = [&](const Value& entry) {
                if (!entry.IsObject()) return false;
                const auto id = FormIDFromGfxEntry(entry);
                std::string text;
                auto readText = [&](const Value& obj) {
                    for (const auto* key : { "text", "displayName", "itemName", "name" }) {
                        Value field;
                        if (obj.GetMember(key, &field) && field.IsString() && field.GetString() &&
                            *field.GetString()) {
                            text = field.GetString();
                            return;
                        }
                    }
                };
                readText(entry);
                if (text.empty()) {
                    for (const auto* key : { "data", "item", "entry", "itemData" }) {
                        Value inner;
                        if (entry.GetMember(key, &inner) && inner.IsObject()) readText(inner);
                        if (!text.empty()) break;
                    }
                }
                if (!id && text.empty()) return false;
                form = id;
                if (node) {
                    Value value;
                    if (entry.GetMember("nodeID", &value)) GfxValueToUInt(value, *node);
                }
                if (count) {
                    Value value;
                    if (entry.GetMember("count", &value)) GfxValueToUInt(value, *count);
                }
                StackIDFromGfxEntry(entry, stack);
                label = std::move(text);
                return true;
            };
            for (const auto* key : { "selectedEntry", "selectedItem", "SelectedEntry" }) {
                Value entry;
                if (list.GetMember(key, &entry) && read(entry)) return true;
            }
            if (indexed) {
                for (const auto* key : { "entryList", "entries", "dataProvider", "_entryList" }) {
                    Value rows, entry;
                    if (list.GetMember(key, &rows) && rows.IsArray() && current < rows.GetArraySize() &&
                        rows.GetElement(current, &entry) && read(entry)) return true;
                }
            }
            return false;
        }

        // Selection and rendering must agree on the same list. Some builds expose
        // selectedEntry directly on the page instead of a child named List_mc.
        bool SelectedPipboyInventorySelection(std::uint32_t index, std::uint32_t& form,
            std::uint32_t& stack, std::string& label, RowValue* owner = nullptr, std::uint32_t* node = nullptr, std::uint32_t* count = nullptr)
        {
            auto* ui = RE::UI::GetSingleton();
            auto pipboy = ui ? ui->GetMenu<RE::PipboyMenu>() : nullptr;
            if (!pipboy || !IsPipboyInventoryContext()) return false;
            auto tryList = [&](const RowValue& list, const char* root, const char* member) {
                if (!ReadLiveRow(list, index, form, stack, label, node, count)) return false;
                if (owner) {
                    *owner = list;
                    static std::string lastPath;
                    auto path = std::string(root) + "." + member +
                        " display=" + std::to_string(list.IsDisplayObject());
                    if (path != lastPath) {
                        Log("PIP_BADGE source=" + path);
                        lastPath = path;
                    }
                }
                return true;
            };
            auto pageRow = [&](const RowValue& page, const char* root) {
                if (!page.IsObject()) return false;
                for (const auto* name : { "List_mc", "ItemList_mc", "itemList", "itemlist",
                        "InventoryList_mc", "InventoryList", "InvList", "scrollList", "List" }) {
                    RowValue list;
                    if (page.GetMember(name, &list) && tryList(list, root, name)) return true;
                }
                return tryList(page, root, "self");
            };
            RowValue page;
            if (pipboy->menuObj.IsObject() && pipboy->menuObj.GetMember("CurrentPage", &page) &&
                pageRow(page, "CurrentPage")) return true;
            return pageRow(*pipboy->inventoryMenuObj.menuObj, "Inventory");
        }

        bool SelectedPipboyInventoryIndex(std::uint32_t& a_selectedIndex);

        // UI task only. Do not retain Scaleform objects across page or menu changes.
        std::atomic_uint32_t markerGeneration{0};
        std::atomic_bool markerPending{false};
        std::atomic_bool markerDirty{false};
        std::vector<PipboyMarker> markerRows;

        bool ReadRowNumber(RE::PipboyValue* value, std::uint32_t& number);
        std::uint64_t RowKey(std::uint32_t form, std::uint32_t index)
        {
            return (static_cast<std::uint64_t>(form) << 32) | index;
        }

        struct MarkerLink { std::uint32_t count, node; };
        using MarkerMap = std::unordered_map<std::uint64_t, MarkerLink>;

        MarkerMap MarkerNodes()
        {
            MarkerMap links;
            auto* manager = RE::PipboyDataManager::GetSingleton();
            if (!manager) return links;
            for (const auto& record : markerRows)
                links.emplace(RowKey(record.formID, record.stackIndex), MarkerLink{record.count, 0});
            if (links.empty()) return links;
            for (auto* row : manager->inventoryData.sortedItems) {
                if (!row) continue;
                auto get = [&](const char* name) {
                    return row->GetMember<RE::PipboyValue*>(RE::BSFixedString(name));
                };
                std::uint32_t form = 0, index = 0, count = 0;
                if (!ReadRowNumber(get("formID"), form)) continue;
                auto* raw = get("StackID");
                if (!raw || raw->GetType() != RE::PipboyValue::kArray) continue;
                const auto& ids = static_cast<RE::PipboyArray*>(raw)->elements;
                if (!ReadRowNumber(get("count"), count)) continue;
                for (auto* value : ids) {
                    if (!ReadRowNumber(value, index)) continue;
                    const auto link = links.find(RowKey(form, index));
                    if (link == links.end() || count != link->second.count) continue;
                    auto& target = link->second;
                    if (target.node) target = {0, 0};
                    else target.node = row->m_id;
                }
            }
            return links;
        }

        class BadgeFocusLog final : public Scaleform::GFx::FunctionHandler
        {
        public:
            void Call(const Params& args) override
            {
                if (!args.args || !args.argCount || !args.args[0].IsString() || !args.args[0].GetString()) return;
                const auto line = std::string_view(args.args[0].GetString()).substr(0, 300);
                Log("PIP_FOCUS " + std::string(line));
            }
        };

        void PaintPipboyMarkers(bool rebuild)
        {
            auto* ui = RE::UI::GetSingleton();
            auto pipboy = ui ? ui->GetMenu<RE::PipboyMenu>() : nullptr;
            if (!pipboy || !pipboy->uiMovie || !pipboy->uiMovie->asMovieRoot ||
                !pipboy->inventoryMenuObj.menuObj || !pipboy->inventoryMenuObj.menuObj->IsDisplayObject()) {
                if (rebuild) markerDirty = true;
                return;
            }
            auto& page = *pipboy->inventoryMenuObj.menuObj;
            auto* movie = pipboy->uiMovie.get();
            RowValue host, name;
            movie->asMovieRoot->CreateString(&name, "AozoraPipboyMarkerLayer");
            if (!page.Invoke("getChildByName", &host, &name, 1)) {
                Log("PIP_BADGE failed=page");
                return;
            }
            const bool mount = !host.IsDisplayObject();
            if (rebuild || mount) markerRows = PipboyMarkers();
            if (mount && markerRows.empty()) return;
            if (mount) {
                RowValue loader, request, url;
                movie->CreateObject(&host, "flash.display.MovieClip");
                movie->CreateObject(&loader, "flash.display.Loader");
                movie->asMovieRoot->CreateString(&url, "AozoraPipboyMarks.swf");
                movie->CreateObject(&request, "flash.net.URLRequest", &url, 1);
                if (!host.IsDisplayObject() || !loader.IsDisplayObject() || !request.IsObject()) {
                    Log("PIP_BADGE failed=objects");
                    return;
                }
                host.SetMember("name", name);
                host.SetMember("mouseEnabled", RowValue(false));
                host.SetMember("mouseChildren", RowValue(false));
                RowValue callback;
                auto* logger = new BadgeFocusLog();
                movie->CreateFunction(&callback, logger, nullptr);
                host.SetMember("aozoraTraceFocus", callback);
                logger->Release();
                if (!host.Invoke("addChild", nullptr, &loader, 1) ||
                    !page.Invoke("addChild", nullptr, &host, 1) ||
                    !loader.Invoke("load", nullptr, &request, 1)) {
                    Log("PIP_BADGE failed=load");
                    return;
                }
            }
            if (pipboy->menuObj.IsObject()) host.SetMember("aozoraRoot", pipboy->menuObj);
            // The reference belongs to this movie only. Never cache it in native state.
            RowValue owner;
            std::uint32_t index = 0xFFFFFFFFu, form = 0, stack = 0xFFFFFFFFu;
            std::string selectedLabel;
            if (SelectedPipboyInventoryIndex(index) &&
                SelectedPipboyInventorySelection(index, form, stack, selectedLabel, &owner)) {
                host.SetMember("aozoraList", owner);
            } else {
                host.SetMember("aozoraList", RowValue());
            }
            // A menu can first mount before its list exists. Relink once selection is available.
            RowValue ready;
            const bool wasReady = host.GetMember("aozoraReady", &ready) && ready.IsBoolean() && ready.GetBoolean();
            const bool listReady = owner.IsObject();
            host.SetMember("aozoraReady", RowValue(listReady));
            if (mount || rebuild || (!wasReady && listReady)) {
                if (!mount && !rebuild) markerRows = PipboyMarkers();
                RowValue rows;
                movie->CreateArray(&rows);
                const auto links = MarkerNodes();
                std::size_t linked = 0;
                for (const auto& marker : markerRows) {
                    RowValue row, label;
                    movie->CreateObject(&row);
                    movie->asMovieRoot->CreateString(&label, marker.label.c_str());
                    row.SetMember("label", label);
                    row.SetMember("form", RowValue(marker.formID));
                    row.SetMember("slot", RowValue(marker.slot));
                    const auto it = links.find(RowKey(marker.formID, marker.stackIndex));
                    const auto node = it == links.end() ? 0u : it->second.node;
                    if (node) ++linked;
                    row.SetMember("node", RowValue(node));
                    row.SetMember("qty", RowValue(marker.count));
                    row.SetMember("unique", RowValue(marker.uniqueLabelCount));
                    rows.PushBack(row);
                }
                const bool sent = host.SetMember("aozoraRows", rows);
                Log("PIP_BADGE mount=" + std::to_string(mount) + " sent=" + std::to_string(sent) +
                    " records=" + std::to_string(markerRows.size()) + " linked=" + std::to_string(linked));
            }
            RowValue status;
            if (host.GetMember("aozoraStatus", &status) && status.IsString() && status.GetString()) {
                static std::string last;
                if (last != status.GetString()) {
                    last = status.GetString();
                    Log("PIP_BADGE state=" + last);
                }
            }
        }

        void QueuePipboyMarkers(bool rebuild)
        {
            if (rebuild) markerDirty = true;
            auto* tasks = F4SE::GetTaskInterface();
            if (!tasks || markerPending.exchange(true)) return;
            const auto generation = markerGeneration.load();
            tasks->AddUITask([generation] {
                if (generation != markerGeneration.load()) return;
                markerPending = false;
                PaintPipboyMarkers(markerDirty.exchange(false));
            });
        }

        bool PipboySelectedIndexFromRoot(
            const Scaleform::GFx::Value* a_root,
            std::uint32_t& a_selectedIndex)
        {
            if (!a_root || !a_root->IsObject()) {
                return false;
            }
            Scaleform::GFx::Value page;
            if (a_root->GetMember("CurrentPage", &page) && page.IsObject()) {
                Scaleform::GFx::Value list;
                if (page.GetMember("List_mc", &list) && list.IsObject() &&
                    SelectedIndexFromGfxObject(list, a_selectedIndex)) {
                    return true;
                }
            }
            // Some Pip-Boy variants expose the inventory page only through
            // the native submenu object. Keep this fallback for FallUI/FIS
            // builds that retain the vanilla menu root but change getters.
            auto* ui = RE::UI::GetSingleton();
            auto pipboy = ui ? ui->GetMenu<RE::PipboyMenu>() : nullptr;
            if (pipboy && pipboy->inventoryMenuObj.menuObj &&
                pipboy->inventoryMenuObj.menuObj->IsObject()) {
                Scaleform::GFx::Value list;
                if (pipboy->inventoryMenuObj.menuObj->GetMember("List_mc", &list) &&
                    list.IsObject() && SelectedIndexFromGfxObject(list, a_selectedIndex)) {
                    return true;
                }
            }
            return false;
        }

        bool PipboyInventoryPageFromRoot(const Scaleform::GFx::Value* a_root)
        {
            if (!a_root || !a_root->IsObject()) {
                return false;
            }
            Scaleform::GFx::Value page;
            if (a_root->GetMember("CurrentPage", &page) && page.IsObject()) {
                Scaleform::GFx::Value list;
                return page.GetMember("List_mc", &list) && list.IsObject();
            }
            auto* ui = RE::UI::GetSingleton();
            auto pipboy = ui ? ui->GetMenu<RE::PipboyMenu>() : nullptr;
            return pipboy && pipboy->inventoryMenuObj.menuObj &&
                pipboy->inventoryMenuObj.menuObj->IsObject();
        }

        bool SelectedPipboyInventoryIndex(std::uint32_t& a_selectedIndex)
        {
            a_selectedIndex = 0;
            auto* ui = RE::UI::GetSingleton();
            auto pipboy = ui ? ui->GetMenu<RE::PipboyMenu>() : nullptr;
            if (!pipboy || !pipboy->inventoryMenuObj.menuObj ||
                !pipboy->inventoryMenuObj.menuObj->IsObject()) {
                return false;
            }

            if (PipboySelectedIndexFromRoot(&pipboy->menuObj, a_selectedIndex)) return true;
            if (pipboy->menuObj.IsObject() &&
                SelectedIndexFromGfxContainer(pipboy->menuObj, a_selectedIndex)) {
                Log("PIPBOY_SELECTION index-source=pipboy-menu");
                return true;
            }
            if (SelectedIndexFromGfxContainer(*pipboy->inventoryMenuObj.menuObj, a_selectedIndex)) {
                Log("PIPBOY_SELECTION index-source=inventory-menu");
                return true;
            }
            return false;
        }

        // Test 8 confirmed that formID is signed and StackID is an array.
        // The sorted position can change when a UI filters, sorts or refreshes.
        bool ReadRowNumber(RE::PipboyValue* value, std::uint32_t& number)
        {
            if (!value) return false;
            const auto type = value->GetType();
            if (type == RE::PipboyValue::kUint8 || type == RE::PipboyValue::kInt8) {
                std::uint8_t byteValue{};
                std::memcpy(&byteValue, reinterpret_cast<const std::byte*>(value) + sizeof(RE::PipboyValue), 1);
                if (type == RE::PipboyValue::kInt8 && byteValue > 127) return false;
                number = byteValue;
                return true;
            }
            if (type != RE::PipboyValue::kInt32 && type != RE::PipboyValue::kUint32) return false;
            static_assert(offsetof(RE::PipboyPrimitiveValue<std::uint32_t>, m_value) == sizeof(RE::PipboyValue));
            std::memcpy(&number, reinterpret_cast<const std::byte*>(value) + sizeof(RE::PipboyValue), sizeof(number));
            return true;
        }

        bool ResolveChoice(std::uint32_t index, PipboyChoice& choice)
        {
            std::uint32_t node = 0, hint = UINT32_MAX;
            if (!SelectedPipboyInventorySelection(index, choice.form, hint, choice.label, nullptr, &node, &choice.count)) {
                Log("PIP_NODE rejected=no-selected-entry");
                return false;
            }
            auto* manager = RE::PipboyDataManager::GetSingleton();
            bool found = false;
            if (node && manager) for (auto* row : manager->inventoryData.sortedItems) {
                if (!row || row->m_id != node) continue;
                found = true;
                auto get = [&](const char* key) {
                    return row->GetMember<RE::PipboyValue*>(RE::BSFixedString(key));
                };
                std::uint32_t form = 0, count = 0;
                if (ReadRowNumber(get("formID"), form) && form) {
                    if (choice.form && form != choice.form) {
                        Log("PIP_NODE rejected=form-conflict");
                        return false;
                    }
                    choice.form = form;
                }
                if (ReadRowNumber(get("count"), count) && count) {
                    if (choice.count && choice.count != count) {
                        Log("PIP_NODE rejected=count-conflict");
                        return false;
                    }
                    choice.count = count;
                }
                choice.nativeRow = form && count && choice.form == form && choice.count == count;
                auto* raw = get("StackID");
                if (raw && raw->GetType() == RE::PipboyValue::kArray) {
                    for (auto* value : static_cast<RE::PipboyArray*>(raw)->elements) {
                        std::uint32_t id = UINT32_MAX;
                        if (!ReadRowNumber(value, id) || id == UINT32_MAX) {
                            Log("PIP_NODE rejected=invalid-index type=" +
                                std::to_string(value ? static_cast<int>(value->GetType()) : -1));
                            return false;
                        }
                        choice.indices.push_back(id);
                    }
                }
                break;
            }
            std::string ids;
            for (auto id : choice.indices) ids += std::to_string(id) + ",";
            Log("PIP_NODE id=" + std::to_string(node) + " found=" + std::to_string(found) +
                " count=" + std::to_string(choice.count) + " ids=[" + ids + "] hint=" +
                std::to_string(hint) + " name=" + choice.label);
            if (!choice.form) return false;
            if (choice.indices.empty()) { choice.nativeRow = false; return !choice.label.empty(); }
            if (hint != UINT32_MAX && std::find(choice.indices.begin(), choice.indices.end(), hint) == choice.indices.end())
                Log("PIP_NODE rejected=hint-conflict");
            return hint == UINT32_MAX ||
                std::find(choice.indices.begin(), choice.indices.end(), hint) != choice.indices.end();
        }

        bool IsFavoriteUserEvent(std::string_view a_event)
        {
            return a_event == "Favorite" || a_event == "Favorites" ||
                a_event == "RShoulder";
        }

        bool IsQuickkeyUserEvent(std::string_view a_event)
        {
            if (a_event == "Quickkey0" || a_event == "QuickkeyMinus" ||
                a_event == "Quickkey-" || a_event == "QuickkeyEquals" ||
                a_event == "Quickkey=") {
                return true;
            }
            constexpr std::string_view prefix = "Quickkey";
            const auto suffix = a_event.starts_with(prefix) ?
                a_event.substr(prefix.size()) : std::string_view{};
            return suffix.size() == 1 && suffix[0] >= '1' && suffix[0] <= '9';
        }

        bool IsQuickkeyButtonEvent(const RE::InputEvent* a_event)
        {
            if (!a_event || a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                return false;
            }
            const auto* button = a_event->As<RE::ButtonEvent>();
            return button && IsQuickkeyUserEvent(button->QUserEvent().c_str());
        }

        void SubmitPipboyAction(std::uint32_t slot)
        {
            std::uint32_t index = UINT32_MAX;
            SelectedPipboyInventoryIndex(index);
            PipboyChoice choice;
            const bool resolved = ResolveChoice(index, choice);
            const bool applied = resolved && ApplyPipboySelection(choice, slot);
            Log("PIP_ACTION index=" + std::to_string(index) + " form=" + std::to_string(choice.form) +
                " slot=" + std::to_string(slot) + " resolved=" + std::to_string(resolved) +
                " applied=" + std::to_string(applied));
            if (applied) {
                QueuePipboyMarkers(true);
                RE::UIUtils::PlayMenuSound("UIMenuOK");
            }
            NotifyPipboyAction(applied, slot < 12);
        }

        void HandlePipboyQuickkey(RE::ButtonEvent* event, std::string_view layer)
        {
            if (!event || event->disabled || ModifiedShortcut(event) || !IsPipboyInventoryContext()) return;
            const auto name = std::string(event->QUserEvent().c_str());
            auto slot = HotkeySlotForCode(event->GetBSButtonCode());
            if (IsQuickkeyUserEvent(name)) {
                const auto suffix = name.substr(8);
                if (suffix == "0") slot = 9;
                else if (suffix == "Minus" || suffix == "-") slot = 10;
                else if (suffix == "Equals" || suffix == "=") slot = 11;
                else slot = suffix[0] - '1';
            }
            if (slot >= 12) return;
            const bool down = event->QJustPressed();
            event->strUserEvent = RE::BSFixedString("");
            event->idCode = -1;
            event->disabled = true;
            event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            if (down) {
                Log("PIP_KEY layer=" + std::string(layer) + " slot=" + std::to_string(slot));
                SubmitPipboyAction(slot);
            }
        }

        void HardBlockFavoritesEscape(RE::ButtonEvent* a_event,
            std::string_view a_layer)
        {
            if (!a_event) {
                return;
            }
            const bool released = a_event->QReleased();
            a_event->strUserEvent = RE::BSFixedString("AozoraBlockedMenuEscape");
            a_event->idCode = -1;
            a_event->disabled = true;
            a_event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            if (released) {
                Log("MENU_ESCAPE_BLOCK layer=" + std::string(a_layer) +
                    " consumed=1 originalCalled=0");
            }
        }

        void PipboyButtonEventHook(
            RE::BSInputEventUser* a_inputUser,
            const RE::ButtonEvent* a_event)
        {
            auto forward = [&] {
                if (g_originalPipboyButtonEvent) {
                    g_originalPipboyButtonEvent(a_inputUser, a_event);
                }
            };
            if (!a_event || !a_inputUser) {
                forward();
                return;
            }
            auto* menu = static_cast<RE::PipboyMenu*>(
                static_cast<RE::IMenu*>(a_inputUser));
            auto* ui = RE::UI::GetSingleton();
            auto current = ui ? ui->GetMenu<RE::PipboyMenu>() : nullptr;
            if (!menu || !current || current.get() != menu || !IsPipboyOpen()) {
                forward();
                return;
            }

            if (a_event->disabled) return;
            const auto userEvent = std::string_view(a_event->QUserEvent().c_str());
            const bool favoriteEvent = IsFavoriteUserEvent(userEvent);
            const bool quickkeyEvent = IsPipboyInventoryContext() && (IsQuickkeyUserEvent(userEvent) ||
                (a_event->device == RE::INPUT_DEVICE::kKeyboard && HotkeySlotForCode(a_event->GetBSButtonCode()) < 12));
            // Skip our and vanilla binding actions without rewriting the shared event.
            if ((quickkeyEvent || (favoriteEvent && IsPipboyInventoryContext())) &&
                ModifiedShortcut(a_event)) return;
            if (quickkeyEvent) {
                HandlePipboyQuickkey(const_cast<RE::ButtonEvent*>(a_event),
                    "pipboy-native");
                return;
            }
            if (!favoriteEvent) {
                forward();
                if (a_event->QReleased()) QueuePipboyMarkers(false);
                return;
            }

            Log("PIPBOY_NATIVE_INPUT event=" + std::string(userEvent));
            if (!IsPipboyInventoryContext()) {
                Log("PIPBOY_NATIVE_INPUT consumed=0 originalCalled=1 reason=context");
                forward();
                return;
            }
            if (a_event->device == RE::INPUT_DEVICE::kKeyboard ? !a_event->QJustPressed() : !a_event->QReleased()) {
                return;
            }
            SubmitPipboyAction(0xFFFFFFFFu);
        }

        void InstallPipboyNativeInputHook()
        {
            if (g_pipboyHookInstalled) {
                return;
            }
            Log("PIPBOY_NATIVE_HOOK install begin");
            try {
                REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::PipboyMenu[1] };
                g_originalPipboyButtonEvent = reinterpret_cast<PipboyButtonEvent_t>(
                    vtable.write_vfunc(8, PipboyButtonEventHook));
                if (!g_originalPipboyButtonEvent) {
                    Log("PIPBOY_NATIVE_HOOK install failed reason=original-null");
                    return;
                }
                g_pipboyHookInstalled = true;
                Log("PIPBOY_NATIVE_HOOK install success runtime=address-library-vtable slot=8");
            } catch (...) {
                g_originalPipboyButtonEvent = nullptr;
                Log("PIPBOY_NATIVE_HOOK install failed reason=exception");
            }
        }

        bool IsFavoritesTrigger(const RE::InputEvent* a_event)
        {
            if (!a_event || a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                return false;
            }
            const auto* button = a_event->As<RE::ButtonEvent>();
            if (!button) {
                return false;
            }
            const auto userEvent = std::string_view(button->QUserEvent().c_str());
            // Match the mapped action rather than the default physical F key,
            // so keyboard remaps follow Quickkeys and F can be reassigned safely.
            return userEvent == "Favorite" || userEvent == "Favorites" ||
                userEvent == "Quickkeys" || userEvent == "Quickkey";
        }

        bool IsMenuCloseTrigger(const RE::InputEvent* a_event)
        {
            if (!a_event || a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                return false;
            }
            const auto* button = a_event->As<RE::ButtonEvent>();
            if (!button) {
                return false;
            }
            const auto code = button->GetBSButtonCode();
            const auto userEvent = std::string_view(button->QUserEvent().c_str());
            return code == RE::BS_BUTTON_CODE::kEscape ||
                code == RE::BS_BUTTON_CODE::kTab ||
                code == RE::BS_BUTTON_CODE::kBackspace ||
                code == RE::BS_BUTTON_CODE::kBButton ||
                code == RE::BS_BUTTON_CODE::kBack ||
                ((button->device == RE::INPUT_DEVICE::kGamepad) &&
                    (userEvent == "Cancel" || userEvent == "Back"));
        }

        bool IsConsoleTrigger(const RE::InputEvent* a_event)
        {
            if (!a_event || a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                return false;
            }
            const auto* button = a_event->As<RE::ButtonEvent>();
            if (!button) {
                return false;
            }
            const auto userEvent = std::string_view(button->QUserEvent().c_str());
            return userEvent == "Console" || userEvent == "ConsoleOpen";
        }

        std::uint32_t HotkeySlotForCode(RE::BS_BUTTON_CODE a_code)
        {
            const auto value = static_cast<std::int32_t>(a_code);
            if (value >= static_cast<std::int32_t>(RE::BS_BUTTON_CODE::k1) &&
                value <= static_cast<std::int32_t>(RE::BS_BUTTON_CODE::k9)) {
                return static_cast<std::uint32_t>(value - static_cast<std::int32_t>(RE::BS_BUTTON_CODE::k1));
            }
            if (a_code == RE::BS_BUTTON_CODE::k0) {
                return 9;
            }
            if (a_code == RE::BS_BUTTON_CODE::kMinus) {
                return 10;
            }
            if (a_code == RE::BS_BUTTON_CODE::kEquals) {
                return 11;
            }
            return 0xFFFFFFFFu;
        }

        bool IsDPadDirection(const RE::InputEvent* a_event)
        {
            if (!a_event || a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                return false;
            }
            const auto* button = a_event->As<RE::ButtonEvent>();
            if (!button) {
                return false;
            }
            const auto userEvent = std::string_view(button->QUserEvent().c_str());
            return userEvent == "QuickkeyUp" || userEvent == "QuickkeyDown" ||
                userEvent == "QuickkeyLeft" || userEvent == "QuickkeyRight" ||
                button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kDPAD_Up ||
                button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kDPAD_Down ||
                button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kDPAD_Left ||
                button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kDPAD_Right;
        }

        bool IsPassiveHudMenu(const RE::IMenu& a_menu)
        {
            const auto menuName = std::string_view(a_menu.menuName.c_str());
            // CursorMenu renders the pointer; FaderMenu renders transitions.
            // Neither owns an independent interactive screen.
            if (menuName == "CursorMenu" || menuName == "FaderMenu") {
                return true;
            }
            const bool namedHud = menuName == "HUDMenu" || menuName == "PowerArmorHUDMenu";
            const bool buttonHints = menuName == "ButtonBarMenu";
            const bool takesInput =
                a_menu.menuFlags.all(RE::UI_MENU_FLAGS::kModal) ||
                a_menu.menuFlags.all(RE::UI_MENU_FLAGS::kUsesCursor) ||
                a_menu.menuFlags.all(RE::UI_MENU_FLAGS::kUsesMenuContext) ||
                a_menu.menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame) ||
                a_menu.menuFlags.all(RE::UI_MENU_FLAGS::kUsesMovementToDirection);
            // Transient third-party display layers need not be HUD-named or
            // AlwaysOpen. Classify them by input ownership instead.
            // A gameplay context alone does not establish menu interaction.
            const bool hasInteractiveContext =
                a_menu.inputContext != RE::UserEvents::INPUT_CONTEXT_ID::kNone &&
                a_menu.inputContext != RE::UserEvents::INPUT_CONTEXT_ID::kMainGameplay;
            return !takesInput && (namedHud || buttonHints || !hasInteractiveContext);
        }

        bool OtherInteractiveMenuOpen(std::string* a_reason = nullptr)
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return true;
            }
            for (const auto& menuHandle : ui->menuStack) {
                auto* menu = menuHandle.get();
                if (!menu || !menu->OnStack() || !menu->IsMenuDisplayEnabled()) {
                    continue;
                }
                if (IsPassiveHudMenu(*menu)) {
                    continue;
                }
                if (a_reason) {
                    *a_reason = "menu=" + std::string(menu->menuName.c_str()) +
                        " flags=" + std::to_string(menu->menuFlags.underlying()) +
                        " input-context=" + std::to_string(menu->inputContext.underlying());
                }
                return true;
            }
            return false;
        }

        std::string GameplayFavoritesBlockReason()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return "ui-missing";
            }
            // Dialogue can remain unpaused and expose passive-looking menu flags.
            // Never infer dialogue from a lingering speaker/target handle.
            if (ui->GetMenuOpen(RE::BSFixedString("DialogueMenu"))) {
                return "dialogue-menu";
            }
            if (auto* topics = RE::MenuTopicManager::GetSingleton(); topics && topics->menuOpen) {
                return "dialogue-active";
            }
            if (ui->menuMode != 0) {
                return "ui-menu-mode=" + std::to_string(ui->menuMode);
            }
            if (auto* main = RE::Main::GetSingleton(); main && main->inMenuMode) {
                return "main-menu-mode";
            }
            if (auto* controls = RE::PlayerControls::GetSingleton();
                controls && controls->blockPlayerInput) {
                return "player-input-blocked";
            }
            // HUD widgets can own input without registering another IMenu.
            // Observe the engine context stack, not only visible menu flags.
            if (auto* mappings = RE::ControlMap::GetSingleton()) {
                if (mappings->byTextEntryCount > 0) {
                    return "text-entry";
                }
                for (const auto context : mappings->contextPriorityStack) {
                    const auto id = context.underlying();
                    using Context = RE::UserEvents::INPUT_CONTEXT_ID;
                    switch (static_cast<Context>(id)) {
                    case Context::kBasicMenuNav:
                    case Context::kThumbNav:
                    case Context::kCursor:
                    case Context::kLThumbCursor:
                    case Context::kConsole:
                    case Context::kBook:
                    case Context::kTFC:
                    case Context::kLockpick:
                    case Context::kVATS:
                    case Context::kVATSPlayback:
                    case Context::kWorkshop:
                    case Context::kWorkshopAddendum:
                    case Context::kRobotModAddendum:
                    case Context::kSitWait:
                    case Context::kLooksMenu:
                    case Context::kPauseMenu:
                    case Context::kLevelUpMenu:
                    case Context::kLevelUpMenuPrevNext:
                    case Context::kMainMenu:
                    case Context::kQuickContainerMenu:
                    case Context::kQuickContainerMenuPerk:
                    case Context::kPlayBinkMenu:
                    case Context::kCreationClub:
                        return "active-input-context=" + std::to_string(id);
                    default:
                        // Gameplay, virtual controller and scope do not by
                        // themselves own an interactive selection interface.
                        break;
                    }
                }
            }
            // Photo modes/free-camera tools may keep their UI outside menuStack.
            if (auto* camera = RE::PlayerCamera::GetSingleton();
                camera && camera->QCameraEquals(RE::CameraState::kFree)) {
                return "free-camera";
            }
            std::string reason;
            OtherInteractiveMenuOpen(&reason);
            return reason;
        }

        bool IsGameplayFavoritesContext()
        {
            return GameplayFavoritesBlockReason().empty();
        }

        void LogDPadContext()
        {
            if (ReadLogLevel() < static_cast<int>(LogLevel::Debug)) {
                return;
            }
            auto* ui = RE::UI::GetSingleton();
            std::string snapshot = "ui-menu-mode=" + std::to_string(ui ? ui->menuMode : 0);
            if (auto* main = RE::Main::GetSingleton()) {
                snapshot += " main-menu-mode=" + std::to_string(main->inMenuMode);
            }
            if (auto* controls = RE::PlayerControls::GetSingleton()) {
                snapshot += " player-input-blocked=" + std::to_string(controls->blockPlayerInput);
            }
            if (ui) {
                for (const auto& menuHandle : ui->menuStack) {
                    const auto* menu = menuHandle.get();
                    if (!menu) {
                        continue;
                    }
                    snapshot += " [" + std::string(menu->menuName.c_str()) +
                        " flags=" + std::to_string(menu->menuFlags.underlying()) +
                        " input-context=" + std::to_string(menu->inputContext.underlying()) +
                        " visible=" + std::to_string(menu->IsMenuDisplayEnabled()) +
                        " passive=" + std::to_string(IsPassiveHudMenu(*menu)) + "]";
                }
            }
            static std::string lastSnapshot;
            if (snapshot != lastSnapshot) {
                Log("DPAD_CONTEXT " + snapshot);
                lastSnapshot = std::move(snapshot);
            }
        }

        void RouteExclusiveButtons(const RE::InputEvent* a_head, ShortcutModifiers::Receiver receiver)
        {
            for (auto* input = a_head; input; input = input->next) {
                const auto* button = input->As<RE::ButtonEvent>();
                if (button && button->QJustPressed() && ReadLogLevel() >= static_cast<int>(LogLevel::Debug)) {
                    const auto reason = GameplayFavoritesBlockReason();
                    Log("INPUT_DIAGNOSTIC code=" + std::to_string(button->idCode) +
                        " device=" + std::to_string(button->device.underlying()) +
                        " raw-event=" + std::string(button->QRawUserEvent().c_str()) +
                        " disabled=" + std::to_string(button->disabled) +
                        " favorites=" + std::to_string(IsFavoritesTrigger(button)) +
                        " dpad=" + std::to_string(IsDPadDirection(button)) +
                        " context=" + (reason.empty() ? "gameplay" : reason));
                    LogDPadContext();
                }
                if (!button || button->disabled ||
                    button->device == RE::INPUT_DEVICE::kMouse || IsConsoleTrigger(button)) {
                    continue;
                }
                if (button->device == RE::INPUT_DEVICE::kKeyboard) {
                    const auto code = button->GetBSButtonCode();
                    const bool shortcut = HotkeySlotForCode(code) < 12 || IsFavoritesTrigger(button) ||
                        IsQuickkeyButtonEvent(button) || code == RE::BS_BUTTON_CODE::kQ ||
                        IsFavoriteUserEvent(button->QUserEvent().c_str());
                    if (shortcut) {
                        const bool fresh = button->QJustPressed();
                        const bool ctrl = fresh && code != RE::BS_BUTTON_CODE::kLControl &&
                            code != RE::BS_BUTTON_CODE::kRControl && GetAsyncKeyState(VK_CONTROL) < 0;
                        const bool shift = fresh && code != RE::BS_BUTTON_CODE::kLShift &&
                            code != RE::BS_BUTTON_CODE::kRShift && GetAsyncKeyState(VK_SHIFT) < 0;
                        const bool first = g_shortcutModifiers.Observe(button->idCode, button, receiver,
                            fresh, ctrl, shift);
                        if (ModifiedShortcut(button) && !FavoritesMenu::IsOpen() && !g_customOpenRequested.load()) {
                            if (first) {
                                // Clear stale ownership without editing the shared keyboard event.
                                const auto key = (static_cast<std::uint64_t>(button->device.underlying()) << 32) |
                                    static_cast<std::uint32_t>(button->idCode);
                                g_exclusiveButtons.erase(key);
                                Log("SHORTCUT_PASS code=" + std::to_string(button->idCode) +
                                    " ctrl=" + std::to_string(ctrl) + " shift=" + std::to_string(shift));
                            }
                            continue;
                        }
                    }
                }
                if (button->device == RE::INPUT_DEVICE::kKeyboard && IsPipboyOpen()) {
                    const auto code = button->GetBSButtonCode();
                    const auto action = std::string_view(button->QUserEvent().c_str());
                    const bool number = HotkeySlotForCode(code) < 12 || IsQuickkeyUserEvent(action);
                    const bool favorite = IsFavoriteUserEvent(action) ||
                        (code == RE::BS_BUTTON_CODE::kQ && action.empty());
                    if ((number || favorite) && IsPipboyInventoryContext()) {
                        auto* event = const_cast<RE::ButtonEvent*>(button);
                        if (favorite) {
                            const bool down = event->QJustPressed();
                            event->disabled = true;
                            event->strUserEvent = RE::BSFixedString("");
                            event->idCode = -1;
                            event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                            if (down) SubmitPipboyAction(0xFFFFFFFFu);
                        } else {
                            HandlePipboyQuickkey(event, "input-receiver");
                        }
                        continue;
                    }
                }
                const auto key = (static_cast<std::uint64_t>(button->device.underlying()) << 32) |
                    static_cast<std::uint32_t>(button->idCode);
                // A fresh down is authoritative even if a previous release
                // never reached these receivers during a menu transition.
                // The other receiver sees disabled=true for this same event,
                // so resetting here cannot dispatch the down twice.
                if (button->QJustPressed() && g_exclusiveButtons.erase(key) != 0) {
                    Log("EXCLUSIVE_INPUT action=reset-stale-press code=" +
                        std::to_string(button->idCode));
                }
                const bool latched = g_exclusiveButtons.contains(key);
                const bool menuOpen = FavoritesMenu::IsOpen();
                const bool pending = g_customOpenRequested.load();
                const bool dpad = IsDPadDirection(button);
                const bool aozoraShortcut = dpad ?
                    DPadActionForInput(button->QUserEvent().c_str(), button->GetBSButtonCode()) ==
                        DPadInputAction::AozoraFavorites : IsFavoritesTrigger(button);
                const auto slot = button->device == RE::INPUT_DEVICE::kKeyboard ?
                    HotkeySlotForCode(button->GetBSButtonCode()) : 0xFFFFFFFFu;
                const bool activate = !menuOpen && !pending && !latched && button->QJustPressed() &&
                    slot < 12 && IsGameplayFavoritesContext() && HasHotkeySlot(slot);
                const bool opensMenu = !activate && !menuOpen && !pending && !latched &&
                    button->QJustPressed() && aozoraShortcut && IsGameplayFavoritesContext();
                if (!activate && !latched && !menuOpen && !pending && !opensMenu) {
                    // In particular, vanilla directions remain byte-for-byte
                    // unchanged while our menu is closed.
                    continue;
                }
                const auto code = button->idCode;
                const bool pressed = button->QJustPressed();
                const bool released = button->QReleased();
                if (opensMenu) {
                    LogDPadContext();
                    Log("EXCLUSIVE_INPUT action=open code=" + std::to_string(code));
                    FavoritesMenu::Open();
                } else if (menuOpen && !latched) {
                    // Deliver the original identity to our UI exactly once,
                    // before hiding it from native and F4SE key listeners.
                    FavoritesMenu::HandlePlayerButton(button);
                }
                if (released) {
                    g_exclusiveButtons.erase(key);
                } else if (pressed || button->QPressed()) {
                    g_exclusiveButtons.insert(key);
                }
                auto* consumed = const_cast<RE::ButtonEvent*>(button);
                consumed->strUserEvent = RE::BSFixedString("");
                consumed->idCode = -1;
                consumed->disabled = true;
                consumed->value = 0.0F;
                consumed->heldDownSecs = 0.0F;
                consumed->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                if (activate) {
                    ++actionRevision;
                    const bool accepted = ActivateHotkeySlot(slot);
                    Log("HOTKEY_SINGLE slot=" + std::to_string(slot) + " accepted=" + std::to_string(accepted));
                }
                if (pressed || released) {
                    Log("EXCLUSIVE_INPUT action=consume code=" + std::to_string(code) +
                        " released=" + std::to_string(released));
                }
            }
        }

        void MenuInputProcessingHook(RE::BSInputEventReceiver* a_self, const RE::InputEvent* a_head)
        {
            RouteExclusiveButtons(a_head, ShortcutModifiers::Receiver::Menu);
            if (g_originalMenuInputProcessing) {
                g_originalMenuInputProcessing(a_self, a_head);
            }
        }

        void PlayerInputProcessingHook(RE::BSInputEventReceiver* a_self, const RE::InputEvent* a_head)
        {
            RouteExclusiveButtons(a_head, ShortcutModifiers::Receiver::Player);
            if (g_originalPlayerInputProcessing) {
                g_originalPlayerInputProcessing(a_self, a_head);
            }
        }

        void CloseVanillaFavoritesMenu()
        {
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::BSFixedString("FavoritesMenu"), RE::UI_MESSAGE_TYPE::kHide);
                Log("VANILLA_MENU_CLOSE queue-hide");
            }
        }

        class VanillaFavoritesMenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent& a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event.menuName == RE::BSFixedString("ExamineMenu")) {
                    QueueWorkshopBoundary(a_event.opening);
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event.menuName == RE::BSFixedString("PipboyMenu")) {
                    ++markerGeneration;
                    markerPending = false;
                    markerDirty = a_event.opening;
                    if (a_event.opening) QueuePipboyMarkers(true);
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (a_event.menuName != RE::BSFixedString("FavoritesMenu")) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                Log(a_event.opening ?
                    "VANILLA_MENU_EVENT opening=true" :
                    "VANILLA_MENU_EVENT opening=false");
                if (a_event.opening) {
                    if (g_customOpenRequested.load() || FavoritesMenu::IsOpen()) {
                        CloseVanillaFavoritesMenu();
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        VanillaFavoritesMenuSink g_vanillaMenuSink;

        bool FavoritesManagerShouldHandleEventHook(
            RE::BSInputEventUser* a_self,
            const RE::InputEvent* a_event)
        {
            if (IsDPadDirection(a_event)) {
                const auto* button = a_event->As<RE::ButtonEvent>();
                const auto action = DPadActionForInput(
                    button->QUserEvent().c_str(), button->GetBSButtonCode());
                // Vanilla mode is an unconditional delegation to the existing
                // consumer. Our menu state and focus gate must not change it.
                if (action == DPadInputAction::VanillaFavorites) {
                    return g_originalFavoritesShouldHandleEvent ?
                        g_originalFavoritesShouldHandleEvent(a_self, a_event) : false;
                }
                if (FavoritesMenu::IsOpen() || g_customOpenRequested.load()) {
                    return false;
                }
                const auto reason = GameplayFavoritesBlockReason();
                if (button->QJustPressed()) {
                    LogDPadContext();
                    Log("DPAD_ROUTE code=" + std::to_string(button->idCode) +
                        " setting=" + std::to_string(static_cast<unsigned>(action)) +
                        " context=" + (reason.empty() ? "gameplay" : reason));
                }
                if (!reason.empty()) {
                    // Preserve the existing hook chain, including mods that
                    // replace the original favorites entry point.
                    return g_originalFavoritesShouldHandleEvent ?
                        g_originalFavoritesShouldHandleEvent(a_self, a_event) : false;
                }
                if (action == DPadInputAction::AozoraFavorites && button->QJustPressed()) {
                    FavoritesMenu::Open();
                }
                // Only this favorites consumer is suppressed. Do not alter
                // code, event name, disabled or handled on the shared event.
                return false;
            }
            if (IsPipboyOpen() && IsQuickkeyButtonEvent(a_event)) {
                HandlePipboyQuickkey(const_cast<RE::ButtonEvent*>(a_event->As<RE::ButtonEvent>()), "favorites-manager");
                return false;
            }
            // Suppress only the vanilla numbered consumer. Leave dialogue/text input intact.
            if (const auto* button = a_event ? a_event->As<RE::ButtonEvent>() : nullptr;
                button && button->device == RE::INPUT_DEVICE::kKeyboard &&
                HotkeySlotForCode(button->GetBSButtonCode()) < 12) {
                return false;
            }
            // Pip-Boy owns its own favorite input path. Preserve that
            // path while replacing the gameplay Favorites action.
            if (IsFavoritesTrigger(a_event) &&
                (IsGameplayFavoritesContext() || FavoritesMenu::IsOpen())) {
                const auto* button = a_event->As<RE::ButtonEvent>();
                if (button && button->QJustPressed() && ReadLogLevel() >= static_cast<int>(LogLevel::Debug)) {
                    Log("VANILLA_MANAGER_BLOCKED input=F/Favorites");
                }
                return false;
            }
            const auto* button = a_event ? a_event->As<RE::ButtonEvent>() : nullptr;
            if (button && button->QJustPressed() && IsFavoritesTrigger(a_event)) {
                Log("VANILLA_MANAGER_PASSTHROUGH reason=blocked-context");
            }
            return g_originalFavoritesShouldHandleEvent ?
                g_originalFavoritesShouldHandleEvent(a_self, a_event) : false;
        }

        class OpenInputHandler final : public RE::BSInputEventUser
        {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* a_event) override
            {
                // Match the stable community pattern: receive every button
                // and thumbstick event, then filter inside the callbacks.
                // Filtering here can miss Quickkeys when the game has not yet
                // populated QUserEvent for the current input device.
                return a_event && (a_event->eventType == RE::INPUT_EVENT_TYPE::kButton ||
                    a_event->eventType == RE::INPUT_EVENT_TYPE::kThumbstick);
            }

            void OnButtonEvent(const RE::ButtonEvent* a_event) override
            {
                if (ModifiedShortcut(a_event)) return;
                if (a_event && FavoritesMenu::IsOpen() &&
                    a_event->GetBSButtonCode() == RE::BS_BUTTON_CODE::kEscape) {
                    auto* event = const_cast<RE::ButtonEvent*>(a_event);
                    const bool justPressed = a_event->QJustPressed();
                    HardBlockFavoritesEscape(event, "menu-controls");
                    if (justPressed) {
                        Log("MENU_INPUT close-key action=queue-hide");
                        FavoritesMenu::Close();
                    }
                    return;
                }
                if (a_event && IsPipboyOpen() &&
                    IsQuickkeyUserEvent(a_event->QUserEvent().c_str())) {
                    // This handler is registered at the front of MenuControls.
                    // Rewrite the event before it can reach Pip-Boy or any
                    // vanilla Quickkey consumer.
                    HandlePipboyQuickkey(const_cast<RE::ButtonEvent*>(a_event),
                        "menu-controls");
                    return;
                }
                if (a_event && IsDPadDirection(a_event)) {
                    const auto action = DPadActionForInput(
                        a_event->QUserEvent().c_str(), a_event->GetBSButtonCode());
                    // Open our menu from the input handler, independently of
                    // whether the native favorites consumer receives input.
                    // Preserve the shared event for all other consumers.
                    if (action == DPadInputAction::AozoraFavorites &&
                        a_event->QJustPressed() && !FavoritesMenu::IsOpen() &&
                        !g_customOpenRequested.load() && IsGameplayFavoritesContext()) {
                        Log("DPAD_OPEN source=menu-controls action=aozora");
                        FavoritesMenu::Open();
                    }
                    return;
                }
                if (!a_event || !a_event->QJustPressed() || !IsFavoritesTrigger(a_event) ||
                    FavoritesMenu::IsOpen() ||
                    !IsGameplayFavoritesContext()) {
                    if (a_event && a_event->QJustPressed() && IsFavoritesTrigger(a_event) &&
                        !FavoritesMenu::IsOpen() && !IsGameplayFavoritesContext()) {
                        Log("INPUT_PASSTHROUGH reason=blocked-context");
                    }
                    return;
                }
                auto* event = const_cast<RE::ButtonEvent*>(a_event);
                if (FavoritesMenu::IsOpen() && IsFavoritesTrigger(a_event)) {
                    event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    Log("MENU_INPUT favorites-key toggle-close");
                    FavoritesMenu::Close();
                    return;
                }
                event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                Log("INPUT_CAPTURED input=F/Favorites action=open-custom-menu");
                FavoritesMenu::Open();
            }
        };

        OpenInputHandler g_openInputHandler;

        class OpenPlayerInputHandler final : public RE::PlayerInputHandler
        {
        public:
            explicit OpenPlayerInputHandler(RE::PlayerControlsData& a_data) :
                RE::PlayerInputHandler(a_data)
            {}

            bool ShouldHandleEvent(const RE::InputEvent* a_event) override
            {
                if (!a_event) {
                    return false;
                }
                if (FavoritesMenu::IsOpen()) {
                    if (IsConsoleTrigger(a_event)) {
                        return false;
                    }
                    return (a_event->eventType == RE::INPUT_EVENT_TYPE::kButton ||
                        a_event->eventType == RE::INPUT_EVENT_TYPE::kThumbstick) &&
                        a_event->device != RE::INPUT_DEVICE::kMouse;
                }
                if (a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
                    return false;
                }
                const auto* button = a_event->As<RE::ButtonEvent>();
                if (!button) {
                    return false;
                }
                if (FavoritesMenu::IsOpen()) {
                    return IsFavoritesTrigger(button) || IsMenuCloseTrigger(button);
                }
                if (IsDPadDirection(button)) {
                    return false;
                }
                if (IsFavoritesTrigger(button)) {
                    return IsGameplayFavoritesContext();
                }
                return false;
            }

            void OnButtonEvent(const RE::ButtonEvent* a_event) override
            {
                if (!a_event) {
                    return;
                }
                if (FavoritesMenu::IsOpen()) {
                    if (a_event->device != RE::INPUT_DEVICE::kMouse &&
                        a_event->GetBSButtonCode() == RE::BS_BUTTON_CODE::kEscape) {
                        auto* event = const_cast<RE::ButtonEvent*>(a_event);
                        const bool justPressed = a_event->QJustPressed();
                        HardBlockFavoritesEscape(event, "player-controls");
                        if (justPressed) {
                            Log("MENU_INPUT close-key action=queue-hide");
                            FavoritesMenu::Close();
                        }
                        return;
                    }
                    if (!IsConsoleTrigger(a_event) && a_event->device != RE::INPUT_DEVICE::kMouse) {
                        FavoritesMenu::HandlePlayerButton(a_event);
                    }
                    return;
                }
                if (IsPipboyOpen() &&
                    IsQuickkeyUserEvent(a_event->QUserEvent().c_str())) {
                    HandlePipboyQuickkey(const_cast<RE::ButtonEvent*>(a_event),
                        "player-controls");
                    return;
                }
                if (IsDPadDirection(a_event)) {
                    return;
                }
                if (!a_event->QJustPressed()) {
                    return;
                }
                if (ModifiedShortcut(a_event) || !IsFavoritesTrigger(a_event)) return;
                if (!IsGameplayFavoritesContext()) {
                    return;
                }
                auto* event = const_cast<RE::ButtonEvent*>(a_event);
                event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                Log("PLAYER_INPUT_CAPTURED input=F/Favorites action=open-custom-menu");
                FavoritesMenu::Open();
            }

            void OnThumbstickEvent(const RE::ThumbstickEvent* a_event) override
            {
                if (FavoritesMenu::IsOpen() && a_event && a_event->device != RE::INPUT_DEVICE::kMouse) {
                    FavoritesMenu::HandlePlayerThumbstick(a_event);
                }
            }
        };

        void Log(std::string_view a_message)
        {
            if (static_cast<std::uint8_t>(ClassifyLogLevel(a_message)) >
                static_cast<std::uint8_t>(ReadLogLevel())) {
                return;
            }
            REX::INFO("[AozoraFavoritesSWF] {}", a_message);
            static std::mutex logMutex;
            std::lock_guard lock(logMutex);
            std::ofstream file("Data/F4SE/Plugins/AozoraFavoritesSWF.log", std::ios::app);
            if (file.is_open()) {
                file << '[' << GetTickCount64() << "] " << a_message << '\n';
            }
        }

        struct ScopedMenuProfile
        {
            std::string_view phase;
            ULONGLONG started{ GetTickCount64() };
            ~ScopedMenuProfile()
            {
                Log("MENU_PROFILE phase=" + std::string(phase) +
                    " ms=" + std::to_string(GetTickCount64() - started));
            }
        };

        void MixSnapshotHash(std::uint64_t& a_hash, std::uint64_t a_value)
        {
            a_hash ^= a_value + 0x9E3779B97F4A7C15ull +
                (a_hash << 6) + (a_hash >> 2);
            a_hash *= 0x100000001B3ull;
        }

        void MixSnapshotString(std::uint64_t& a_hash, std::string_view a_value)
        {
            for (const auto character : a_value) {
                MixSnapshotHash(a_hash, static_cast<unsigned char>(character));
            }
            MixSnapshotHash(a_hash, 0);
        }

        std::uint64_t SnapshotStateHash(
            const std::vector<FavoriteSnapshotEntry>& a_entries,
            std::uint32_t a_category,
            std::uint32_t a_selected,
            std::uint32_t a_focusSource,
            int a_iconMode,
            bool a_showItemInnerName,
            bool a_mascotEnabled,
            const ThemeSettings& a_theme,
            const LayoutSettings& a_layout)
        {
            std::uint64_t hash = 1469598103934665603ull;
            MixSnapshotHash(hash, a_category);
            MixSnapshotHash(hash, a_selected);
            MixSnapshotHash(hash, a_focusSource);
            MixSnapshotHash(hash, static_cast<std::uint64_t>(a_iconMode));
            MixSnapshotHash(hash, a_showItemInnerName ? 1 : 0);
            MixSnapshotHash(hash, a_mascotEnabled ? 1 : 0);
            MixSnapshotHash(hash, static_cast<std::uint64_t>(a_theme.mode));
            MixSnapshotHash(hash, static_cast<std::uint64_t>(a_theme.preset));
            MixSnapshotHash(hash, std::bit_cast<std::uint32_t>(a_theme.r));
            MixSnapshotHash(hash, std::bit_cast<std::uint32_t>(a_theme.g));
            MixSnapshotHash(hash, std::bit_cast<std::uint32_t>(a_theme.b));

            // SkyuiLikeLayout is composed exclusively of floats, including
            // the five float fields in each mascot entry. Hashing those
            // values keeps layout-editor changes visible to the cache.
            const auto* layoutValues = reinterpret_cast<const float*>(
                std::addressof(a_layout.skyuiLike16x9));
            constexpr auto layoutValueCount = sizeof(SkyuiLikeLayout) / sizeof(float);
            for (std::size_t index = 0; index < layoutValueCount; ++index) {
                MixSnapshotHash(hash, std::bit_cast<std::uint32_t>(layoutValues[index]));
            }
            MixSnapshotHash(hash, a_layout.editorMode ? 1 : 0);
            MixSnapshotHash(hash, std::bit_cast<std::uint32_t>(a_layout.refreshSeconds));

            for (const auto& entry : a_entries) {
                MixSnapshotHash(hash, entry.formID);
                MixSnapshotHash(hash, entry.instanceKey);
                MixSnapshotHash(hash, entry.hotkeySlot);
                MixSnapshotHash(hash, entry.count);
            MixSnapshotHash(hash, entry.status);
                MixSnapshotHash(hash, entry.equipped ? 1 : 0);
                MixSnapshotHash(hash, entry.useCount);
                MixSnapshotString(hash, entry.name);
                MixSnapshotString(hash, entry.type);
                MixSnapshotString(hash, entry.iconLibrary);
                MixSnapshotString(hash, entry.iconClass);
                MixSnapshotString(hash, entry.fusionKey);
                MixSnapshotString(hash, entry.iconCategory);
            }
            return hash;
        }

        RE::BSFixedString MenuName()
        {
            return RE::BSFixedString(FavoritesMenu::MENU_NAME.data());
        }

        struct MenuActivation {
            std::uint32_t form;
            std::uint64_t key;
        };
        std::optional<MenuActivation> pendingActivation;

        void ScheduleFavoriteActivation(std::uint32_t form, std::uint64_t key)
        {
            if (pendingActivation || g_closeQueued || !FavoritesMenu::IsOpen()) return;
            pendingActivation = MenuActivation{form, key};
            FavoritesMenu::Close();
        }

        void ScheduleFavoriteRemoval(std::uint32_t a_formID, std::uint64_t a_instanceKey)
        {
            if (auto* tasks = F4SE::GetTaskInterface()) {
                tasks->AddTask([a_formID, a_instanceKey] {
                    const bool result = RemoveFavorite(a_formID, a_instanceKey);
                    FavoritesMenu::WriteLog("UI_ACTION remove result=" + std::to_string(result ? 1 : 0));
                    FavoritesMenu::RefreshSnapshotIfOpen();
                });
            }
        }

        void ScheduleHotkeyAssignment(
            std::uint32_t a_formID,
            std::uint64_t a_instanceKey,
            std::uint32_t a_slot)
        {
            if (auto* tasks = F4SE::GetTaskInterface()) {
                tasks->AddTask([a_formID, a_instanceKey, a_slot] {
                    const bool result = AssignHotkey(a_formID, a_instanceKey, a_slot);
                    FavoritesMenu::WriteLog("UI_ACTION assign-hotkey result=" + std::to_string(result ? 1 : 0));
                    FavoritesMenu::RefreshSnapshotIfOpen();
                });
            }
        }

        void SetGameplayHandlersEnabled(bool a_enabled)
        {
            auto* controls = RE::PlayerControls::GetSingleton();
            if (!controls) {
                return;
            }
            auto set = [a_enabled](auto* a_handler) {
                if (a_handler) {
                    reinterpret_cast<RE::PlayerInputHandler*>(a_handler)->inputEventHandlingEnabled = a_enabled;
                }
            };
            set(controls->lookHandler);
            set(controls->sprintHandler);
            set(controls->readyWeaponHandler);
            set(controls->autoMoveHandler);
            set(controls->toggleRunHandler);
            set(controls->activateHandler);
            set(controls->jumpHandler);
            set(controls->attackHandler);
            set(controls->runHandler);
            set(controls->sneakHandler);
            set(controls->togglePOVHandler);
            set(controls->meleeThrowHandler);
            set(controls->grabRotationHandler);
        }

    }

    namespace
    {
        void EnsureAozoraTranslations(RE::BSScaleformManager* a_scaleform)
        {
            static bool loaded = false;
            if (loaded || !a_scaleform || !a_scaleform->loader) {
                return;
            }
            auto* translator = a_scaleform->GetTranslator();
            if (!translator) {
                return;
            }
            translator->AddTranslationsMod("AozoraFavorites");
            translator->Release();
            loaded = true;
            Log("TRANSLATIONS loaded mod=AozoraFavorites");
        }
    }

    FavoritesMenu::FavoritesMenu()
    {
        ScopedMenuProfile profile{ "constructor-swf" };
        ScopedSettingsRead settingsRead;
        categoryIndex_ = std::min(g_lastCategoryIndex, 3u);
        menuFlags.set(RE::UI_MENU_FLAGS::kModal);
        menuFlags.set(RE::UI_MENU_FLAGS::kUsesMenuContext);
        menuFlags.set(RE::UI_MENU_FLAGS::kUsesCursor);
        menuFlags.set(RE::UI_MENU_FLAGS::kUpdateUsesCursor);
        menuFlags.set(RE::UI_MENU_FLAGS::kUsesMovementToDirection);
        menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
        depthPriority = RE::UI_DEPTH_PRIORITY::kStandard;
        inputContext = RE::UserEvents::INPUT_CONTEXT_ID::kQuickContainerMenu;

        auto* scaleform = RE::BSScaleformManager::GetSingleton();
        EnsureAozoraTranslations(scaleform);
        Log("MENU_CODE_OBJECT mapping-start");
        MapCodeObjectFunctions();
        bool loaded = false;
        if (scaleform) {
            ScopedMenuProfile loadProfile{ "load-movie" };
            // Use the native LoadMovie entry first. Besides being the path
            // used by Bethesda's menus, it is the entry intercepted by F4SE
            // for installing the global root.f4se Scaleform object. Keep the
            // CommonLib LoadMovieEx path as a compatibility fallback for
            // runtimes where the direct entry rejects a loose SWF path.
            loaded = scaleform->LoadMovie(
                *this,
                uiMovie,
                MENU_NAME.data(),
                "root1.BGSCodeObj",
                Scaleform::GFx::Movie::ScaleModeType::kShowAll,
                0.0F);
            Log(std::string("MENU_SWF_LOAD direct=") + (loaded ? "ok" : "failed"));
            if (!loaded) {
                loaded = scaleform->LoadMovieEx(
                    *this,
                    MOVIE_PATH,
                    "root1.BGSCodeObj",
                    Scaleform::GFx::Movie::ScaleModeType::kShowAll,
                    0.0F);
                Log(std::string("MENU_SWF_LOAD ex=") + (loaded ? "ok" : "failed"));
            }
        }
        if (loaded) {
            movieLoaded_ = true;
            g_menu = this;
            Log("MENU_CODE_OBJECT mapping-complete path=root1.BGSCodeObj");
            InstallDirectCodeObjectFunctions();
            Scaleform::GFx::Value f4seObject;
            Scaleform::GFx::Value rootF4seObject;
            const bool f4seFound = uiMovie->GetVariable(
                std::addressof(f4seObject), "root1.f4se");
            const bool rootF4seFound = uiMovie->GetVariable(
                std::addressof(rootF4seObject), "root.f4se");
            const bool mountImageFound = f4seFound && f4seObject.IsObject() &&
                f4seObject.HasMember("MountImage");
            const bool rootMountImageFound = rootF4seFound && rootF4seObject.IsObject() &&
                rootF4seObject.HasMember("MountImage");
            Log("F4SE_SCALEFORM_OBJECT root1=" + std::to_string(f4seFound ? 1 : 0) +
                " object=" + std::to_string(f4seFound && f4seObject.IsObject() ? 1 : 0) +
                " mountImage=" + std::to_string(mountImageFound ? 1 : 0) +
                " root=" + std::to_string(rootF4seFound ? 1 : 0) +
                " rootMountImage=" + std::to_string(rootMountImageFound ? 1 : 0));
            Log("MENU_CONSTRUCTOR swf=loaded path=Interface/AozoraFavoritesMenu.swf");
        } else {
            Log("MENU_CONSTRUCTOR swf=load-failed path=Interface/AozoraFavoritesMenu.swf");
        }
    }

    void FavoritesMenu::WriteLog(std::string_view a_message)
    {
        Log(a_message);
    }

    FavoritesMenu::~FavoritesMenu()
    {
        EndSession();
        if (g_menu == this) {
            g_menu = nullptr;
        }
    }

    void FavoritesMenu::MapCodeObjectFunctions()
    {
        MapCodeMethodToASFunction("Initialize", static_cast<std::int32_t>(NativeFunction::kInitialize));
        MapCodeMethodToASFunction("Close", static_cast<std::int32_t>(NativeFunction::kClose));
        MapCodeMethodToASFunction("RequestPause", static_cast<std::int32_t>(NativeFunction::kRequestPause));
        MapCodeMethodToASFunction("RequestSnapshot", static_cast<std::int32_t>(NativeFunction::kRequestSnapshot));
        MapCodeMethodToASFunction("ActivateFavorite", static_cast<std::int32_t>(NativeFunction::kActivateFavorite));
        MapCodeMethodToASFunction("RemoveFavorite", static_cast<std::int32_t>(NativeFunction::kRemoveFavorite));
        MapCodeMethodToASFunction("AssignHotkey", static_cast<std::int32_t>(NativeFunction::kAssignHotkey));
        MapCodeMethodToASFunction("SelectCategory", static_cast<std::int32_t>(NativeFunction::kSelectCategory));
        MapCodeMethodToASFunction("WriteLog", static_cast<std::int32_t>(NativeFunction::kWriteLog));
    }

    void FavoritesMenu::InstallDirectCodeObjectFunctions()
    {
        if (!uiMovie) {
            return;
        }
        Scaleform::GFx::Value codeObject;
        if (!uiMovie->GetVariable(std::addressof(codeObject), "root1.BGSCodeObj") ||
            !codeObject.IsObject()) {
            Log("DIRECT_AS3_BIND failed root1.BGSCodeObj lookup");
            return;
        }
        constexpr std::array functions{
            std::pair{ "Initialize", NativeFunction::kInitialize },
            std::pair{ "Close", NativeFunction::kClose },
            std::pair{ "RequestPause", NativeFunction::kRequestPause },
            std::pair{ "RequestSnapshot", NativeFunction::kRequestSnapshot },
            std::pair{ "ActivateFavorite", NativeFunction::kActivateFavorite },
            std::pair{ "RemoveFavorite", NativeFunction::kRemoveFavorite },
            std::pair{ "AssignHotkey", NativeFunction::kAssignHotkey },
            std::pair{ "SelectFavorite", NativeFunction::kSelectFavorite },
            std::pair{ "SelectCategory", NativeFunction::kSelectCategory },
            std::pair{ "WriteLog", NativeFunction::kWriteLog }
        };
        for (const auto& [name, function] : functions) {
            auto* handler = new DirectNativeFunctionHandler();
            Scaleform::GFx::Value callback;
            uiMovie->CreateFunction(std::addressof(callback), handler,
                reinterpret_cast<void*>(static_cast<std::intptr_t>(function)));
            const bool bound = codeObject.SetMember(name, callback);
            handler->Release();
            Log(std::string("DIRECT_AS3_BIND ") + name + (bound ? "=ok" : "=failed"));
        }
    }

    void FavoritesMenu::Call(const Params& a_params)
    {
        const auto function = static_cast<NativeFunction>(reinterpret_cast<std::intptr_t>(a_params.userData));
        Log("AS3_CALL function=" + std::to_string(static_cast<std::int32_t>(function)) +
            " args=" + std::to_string(a_params.argCount));
        switch (function) {
        case NativeFunction::kInitialize:
            if (sessionActive_ && !snapshotCacheValid_) PushSnapshot();
            break;
        case NativeFunction::kClose:
            Close();
            break;
        case NativeFunction::kRequestPause:
            RequestPause();
            break;
        case NativeFunction::kRequestSnapshot:
            PushSnapshot();
            break;
        case NativeFunction::kActivateFavorite:
            {
                const auto formID = ParamUInt32(a_params, 0);
                const auto instanceKey = ParamUInt64(a_params, 1);
                Log("UI_ACTION activate queued form=" + std::to_string(formID));
                ScheduleFavoriteActivation(formID, instanceKey);
            }
            break;
        case NativeFunction::kRemoveFavorite:
            {
                const auto formID = ParamUInt32(a_params, 0);
                const auto instanceKey = ParamUInt64(a_params, 1);
                Log("UI_ACTION remove queued form=" + std::to_string(formID));
                ScheduleFavoriteRemoval(formID, instanceKey);
            }
            break;
        case NativeFunction::kAssignHotkey:
            {
                const auto formID = ParamUInt32(a_params, 0);
                const auto instanceKey = ParamUInt64(a_params, 1);
                const auto slot = ParamUInt32(a_params, 2);
                Log("UI_ACTION assign-hotkey queued form=" + std::to_string(formID));
                ScheduleHotkeyAssignment(formID, instanceKey, slot);
            }
            break;
        case NativeFunction::kSelectFavorite:
            SelectIdentityNative(ParamUInt32(a_params, 0), ParamUInt64(a_params, 1));
            break;
        case NativeFunction::kSelectCategory:
            SelectCategoryNative(ParamUInt32(a_params, 0));
            break;
        case NativeFunction::kWriteLog:
            WriteLog(ParamString(a_params, 0));
            break;
        default:
            Log("Unknown AS3 native function");
            break;
        }
    }

    void FavoritesMenu::OnAddedToMenuStack()
    {
        stickNavigation_ = {};
        RE::GameMenuBase::OnAddedToMenuStack();
        g_closeQueued = false;
        if (!movieLoaded_ || !uiMovie) {
            Log("MENU_STACK opening=true but swf-not-loaded; closing");
            Close();
            return;
        }
        ScopedSettingsRead settingsRead;
        ++actionRevision;
        pendingActivation.reset();
        BeginSession();
        g_customOpenRequested = false;
        InitializeStore();
        if (ReadLogLevel() >= static_cast<int>(LogLevel::Debug)) CaptureWeaponIdentity();
        PushSnapshot();
    }

    void FavoritesMenu::OnRemovedFromMenuStack()
    {
        stickNavigation_ = {};
        const auto request = pendingActivation;
        pendingActivation.reset();
        EndSession();
        g_closeQueued = false;
        g_customOpenRequested = false;
        Log("MENU_STACK opening=false");
        RE::GameMenuBase::OnRemovedFromMenuStack();
        if (request) {
            if (auto* tasks = F4SE::GetTaskInterface()) {
                const auto revision = ++actionRevision;
                tasks->AddTask([request, revision] {
                    if (actionRevision != revision || FavoritesMenu::IsOpen()) return;
                    const bool accepted = ActivateFavorite(request->form, request->key);
                    Log("UI_ACTION activate accepted=" + std::to_string(accepted));
                });
            }
        }
    }

    bool FavoritesMenu::ShouldHandleEvent(const RE::InputEvent* a_event)
    {
        if (!a_event || !OnStack() || IsConsoleTrigger(a_event)) {
            return false;
        }
        return a_event->eventType == RE::INPUT_EVENT_TYPE::kButton ||
            a_event->eventType == RE::INPUT_EVENT_TYPE::kThumbstick;
    }

    void FavoritesMenu::OnButtonEvent(const RE::ButtonEvent* a_event)
    {
        if (!a_event) {
            return;
        }

        const auto code = a_event->GetBSButtonCode();
        const bool close = a_event->QJustPressed() && IsMenuCloseTrigger(a_event);

        auto* event = const_cast<RE::ButtonEvent*>(a_event);
        if (close) {
            if (code == RE::BS_BUTTON_CODE::kEscape) {
                HardBlockFavoritesEscape(event, "favorites-menu");
            }
            event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            Log("MENU_INPUT close-key action=queue-hide");
            if (code == RE::BS_BUTTON_CODE::kEscape) {
                RequestPause();
            } else {
                Close();
            }
            return;
        }

        // Keep keyboard/gamepad input inside the modal menu. Leave mouse
        // buttons available to the Scaleform movie for its own click events.
        // The sidebar is modal. Do not let a chord rebind a slot, remove a row or close it.
        if (ModifiedShortcut(a_event) && (HotkeySlotForCode(code) < 12 ||
            code == RE::BS_BUTTON_CODE::kQ || IsFavoritesTrigger(a_event))) {
            event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            return;
        }
        if (a_event->device != RE::INPUT_DEVICE::kMouse &&
            a_event->QJustPressed() && IsFavoritesTrigger(a_event)) {
            event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            Log("MENU_INPUT favorites-key toggle-close");
            Close();
            return;
        }
        if (a_event->device == RE::INPUT_DEVICE::kKeyboard && a_event->QJustPressed()) {
            focusSource_ = 1;
            const auto slot = HotkeySlotForCode(a_event->GetBSButtonCode());
            if (slot < 12) {
                AssignSelectionHotkey(slot);
                Log("MENU_INPUT assign-hotkey slot=" + std::to_string(slot));
            }
        }
        if (a_event->QJustPressed()) {
            const auto navCode = a_event->GetBSButtonCode();
            const auto focusSource = a_event->device == RE::INPUT_DEVICE::kGamepad ? 2u : 1u;
            if (navCode == RE::BS_BUTTON_CODE::kUp || navCode == RE::BS_BUTTON_CODE::kW ||
                navCode == RE::BS_BUTTON_CODE::kDPAD_Up) {
                MoveSelectionNative(-1, focusSource);
                Log("MENU_INPUT navigation=up native");
            } else if (navCode == RE::BS_BUTTON_CODE::kDown || navCode == RE::BS_BUTTON_CODE::kS ||
                navCode == RE::BS_BUTTON_CODE::kDPAD_Down) {
                MoveSelectionNative(1, focusSource);
                Log("MENU_INPUT navigation=down native");
            } else if (navCode == RE::BS_BUTTON_CODE::kLeft || navCode == RE::BS_BUTTON_CODE::kA ||
                navCode == RE::BS_BUTTON_CODE::kDPAD_Left) {
                MoveCategoryNative(-1, focusSource);
                Log("MENU_INPUT navigation=category-left native");
            } else if (navCode == RE::BS_BUTTON_CODE::kRight || navCode == RE::BS_BUTTON_CODE::kD ||
                navCode == RE::BS_BUTTON_CODE::kDPAD_Right) {
                MoveCategoryNative(1, focusSource);
                Log("MENU_INPUT navigation=category-right native");
            } else if (navCode == RE::BS_BUTTON_CODE::kE || navCode == RE::BS_BUTTON_CODE::kAButton) {
                ActivateSelectionNative();
                Log("MENU_INPUT action=activate native");
            } else if (navCode == RE::BS_BUTTON_CODE::kQ || navCode == RE::BS_BUTTON_CODE::kXButton) {
                RemoveSelectionNative();
                Log("MENU_INPUT action=remove native");
            }
        }
        if (a_event->device != RE::INPUT_DEVICE::kMouse) {
            event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            // The custom menu already consumed keyboard/gamepad navigation.
            // Do not pass the same event through IMenu, otherwise Fallout's
            // movement handler can move the world camera until focus catches up.
            return;
        }
        RE::IMenu::OnButtonEvent(a_event);
    }

    void FavoritesMenu::AdvanceMovie(float delta, std::uint64_t time)
    {
        if (!uiMovie || !OnStack() || !IsMenuDisplayEnabled() || g_closeQueued) {
            stickNavigation_ = {};
        } else if (const auto step = stickNavigation_.Repeat(GetTickCount64())) {
            MoveSelectionNative(step, 2);
            Log("STICK_NAV repeat=" + std::to_string(step));
        }
        if (sessionActive_ && !g_closeQueued && uiMovie && OnStack() && IsMenuDisplayEnabled() &&
            !fusionPending_.empty()) PollFusionIcons();
        RE::GameMenuBase::AdvanceMovie(delta, time);
    }

    void FavoritesMenu::OnThumbstickEvent(const RE::ThumbstickEvent* a_event)
    {
        if (!a_event || !uiMovie) {
            return;
        }
        auto* event = const_cast<RE::ThumbstickEvent*>(a_event);
        event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
        if (a_event->QIDCode() != RE::ThumbstickEvent::kLeft) return;
        using Stick = StickNavigation;
        auto dir = Stick::None;
        switch (a_event->currDir) {
        case RE::DIRECTION_VAL::kUp: dir = Stick::Up; break;
        case RE::DIRECTION_VAL::kDown: dir = Stick::Down; break;
        case RE::DIRECTION_VAL::kLeft: dir = Stick::Left; break;
        case RE::DIRECTION_VAL::kRight: dir = Stick::Right; break;
        default: break;
        }
        if (!stickNavigation_.Press(a_event->xValue, a_event->yValue, dir, GetTickCount64())) return;
        if (dir == Stick::Left || dir == Stick::Right) {
            MoveCategoryNative(dir == Stick::Left ? -1 : 1, 2);
            Log("STICK_NAV category=" + std::to_string(categoryIndex_));
        } else {
            MoveSelectionNative(static_cast<int>(dir), 2);
            Log("STICK_NAV step=" + std::to_string(static_cast<int>(dir)));
        }
    }

    void FavoritesMenu::PushStatus(const char* a_status)
    {
        if (!uiMovie || !a_status) {
            return;
        }
        Scaleform::GFx::Value status{ a_status };
        uiMovie->Invoke("root1.Menu_mc.ApplyStatus", nullptr, std::addressof(status), 1);
    }

    bool FavoritesMenu::UpdateSelectionVisual()
    {
        if (!uiMovie || !uiMovie->asMovieRoot) {
            return false;
        }
        Scaleform::GFx::Value arguments[2]{
            Scaleform::GFx::Value(selectedIndex_),
            Scaleform::GFx::Value(focusSource_)
        };
        Scaleform::GFx::Value result;
        const bool invoked = uiMovie->Invoke(
            "root1.Menu_mc.UpdateSelectionOnly", std::addressof(result), arguments, 2);
        const bool updated = invoked && result.IsBoolean() && result.GetBoolean();
        Log("SNAPSHOT_SELECTION_ONLY index=" + std::to_string(selectedIndex_) +
            " updated=" + std::to_string(updated ? 1 : 0));
        return updated;
    }

    std::vector<std::size_t> FavoritesMenu::VisibleEntryIndexes() const
    {
        std::vector<std::size_t> result;
        result.reserve(entries_.size());
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto& type = entries_[i].type;
            const bool visible = categoryIndex_ == 0 ||
                (categoryIndex_ == 1 && type == "WEAP") ||
                (categoryIndex_ == 2 && type == "ARMO") ||
                (categoryIndex_ == 3 && type == "ALCH");
            if (visible) {
                result.push_back(i);
            }
        }
        return result;
    }

    void FavoritesMenu::MoveSelectionNative(int a_delta, std::uint32_t a_focusSource)
    {
        focusSource_ = a_focusSource;
        const auto visible = VisibleEntryIndexes();
        if (visible.empty()) {
            selectedIndex_ = 0;
            return;
        }
        const auto count = static_cast<int>(visible.size());
        auto next = static_cast<int>(selectedIndex_) + a_delta;
        if (next < 0) {
            next = count - 1;
        }
        if (next >= count) {
            next = 0;
        }
        selectedIndex_ = static_cast<std::uint32_t>(next);
        Log("NATIVE_SELECTION index=" + std::to_string(selectedIndex_) +
            " category=" + std::to_string(categoryIndex_));
        if (!UpdateSelectionVisual()) {
            // Scrolling to a row outside the current viewport and switching
            // keyboard/gamepad hint sets still require the full snapshot.
            PushSnapshot();
        }
    }

    void FavoritesMenu::MoveCategoryNative(int a_delta, std::uint32_t a_focusSource)
    {
        focusSource_ = a_focusSource;
        auto next = static_cast<int>(categoryIndex_) + a_delta;
        if (next < 0) {
            next = 3;
        }
        if (next > 3) {
            next = 0;
        }
        categoryIndex_ = static_cast<std::uint32_t>(next);
        g_lastCategoryIndex = categoryIndex_;
        selectedIndex_ = 0;
        Log("NATIVE_CATEGORY index=" + std::to_string(categoryIndex_));
        PushSnapshot();
    }

    void FavoritesMenu::ActivateSelectionNative()
    {
        const auto visible = VisibleEntryIndexes();
        if (visible.empty() || selectedIndex_ >= visible.size()) {
            Log("NATIVE_ACTION activate skipped=no-selection");
            return;
        }
        const auto& entry = entries_[visible[selectedIndex_]];
        Log("NATIVE_ACTION activate form=" + std::to_string(entry.formID));
        ScheduleFavoriteActivation(entry.formID, entry.instanceKey);
    }

    void FavoritesMenu::RemoveSelectionNative()
    {
        const auto visible = VisibleEntryIndexes();
        if (visible.empty() || selectedIndex_ >= visible.size()) {
            Log("NATIVE_ACTION remove skipped=no-selection");
            return;
        }
        const auto& entry = entries_[visible[selectedIndex_]];
        Log("NATIVE_ACTION remove form=" + std::to_string(entry.formID));
        ScheduleFavoriteRemoval(entry.formID, entry.instanceKey);
    }

    void FavoritesMenu::AssignSelectionHotkey(std::uint32_t a_slot)
    {
        const auto visible = VisibleEntryIndexes();
        if (a_slot >= 12 || visible.empty() || selectedIndex_ >= visible.size()) {
            return;
        }
        const auto& entry = entries_[visible[selectedIndex_]];
        Log("NATIVE_ACTION assign-hotkey form=" + std::to_string(entry.formID) +
            " slot=" + std::to_string(a_slot));
        ScheduleHotkeyAssignment(entry.formID, entry.instanceKey, a_slot);
    }

    void FavoritesMenu::SelectCategoryNative(std::uint32_t a_category)
    {
        if (a_category > 3) {
            return;
        }
        categoryIndex_ = a_category;
        g_lastCategoryIndex = categoryIndex_;
        selectedIndex_ = 0;
        focusSource_ = 3;
        Log("NATIVE_CATEGORY mouse index=" + std::to_string(categoryIndex_));
        PushSnapshot();
    }

    void FavoritesMenu::SelectIdentityNative(std::uint32_t a_formID, std::uint64_t a_instanceKey)
    {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto& entry = entries_[i];
            if (entry.formID != a_formID || entry.instanceKey != a_instanceKey) {
                continue;
            }
            const auto visible = VisibleEntryIndexes();
            for (std::size_t selected = 0; selected < visible.size(); ++selected) {
                if (visible[selected] == i) {
                    selectedIndex_ = static_cast<std::uint32_t>(selected);
                    focusSource_ = 3;
                    Log("NATIVE_SELECTION mouse index=" + std::to_string(selectedIndex_));
                    return;
                }
            }
        }
    }

    void FavoritesMenu::PushSnapshot()
    {
        ScopedMenuProfile profile{ "snapshot-total" };
        ScopedSettingsRead settingsRead;
        if (!uiMovie || !uiMovie->asMovieRoot) {
            return;
        }
        if (categoryIndex_ > 3) {
            categoryIndex_ = 0;
        }
        g_lastCategoryIndex = categoryIndex_;
        {
            ScopedMenuProfile scan{ "store" };
            entries_ = Snapshot(true);
        }
        const auto visible = VisibleEntryIndexes();
        if (visible.empty()) {
            selectedIndex_ = 0;
        } else if (selectedIndex_ >= visible.size()) {
            selectedIndex_ = static_cast<std::uint32_t>(visible.size() - 1);
        }
        const auto iconMode = ReadIconMode();
        const auto showItemInnerName = ReadShowItemInnerName();
        const auto mascotEnabled = ReadMascotEnabled();
        const auto themeSettings = ReadThemeSettings();
        const auto layoutSettings = ReadLayoutSettings();
        const auto entryHash = SnapshotStateHash(
            entries_, categoryIndex_, selectedIndex_, focusSource_, iconMode,
            showItemInnerName, mascotEnabled, themeSettings, layoutSettings);
        if (snapshotCacheValid_ && lastCategory_ == categoryIndex_ &&
            lastSelected_ == selectedIndex_ && lastEntryHash_ == entryHash) {
            Log("SNAPSHOT_SKIP category=" + std::to_string(categoryIndex_) +
                " selected=" + std::to_string(selectedIndex_) +
                " hash=" + std::to_string(entryHash));
            return;
        }
        fusionPending_.clear();
        fusionRevision_ = Fusion::Revision();
        std::size_t readyIcons = 0;
        Scaleform::GFx::Value snapshot;
        Scaleform::GFx::Value items;
        uiMovie->CreateArray(std::addressof(items));
        for (const auto& entry : entries_) {
            Scaleform::GFx::Value item;
            uiMovie->CreateObject(std::addressof(item));
            item.SetMember("formID", Scaleform::GFx::Value(entry.formID));

            char instanceKey[24]{};
            std::snprintf(instanceKey, sizeof(instanceKey), "%016llX",
                static_cast<unsigned long long>(entry.instanceKey));
            item.SetMember("instanceKey", Scaleform::GFx::Value(instanceKey));

            item.SetMember("hotkey", Scaleform::GFx::Value(entry.hotkeySlot == 0xFFFFFFFFu ? -1 :
                static_cast<std::int32_t>(entry.hotkeySlot)));
            Scaleform::GFx::Value name;
            uiMovie->asMovieRoot->CreateString(std::addressof(name), entry.name.c_str());
            item.SetMember("name", name);
            Scaleform::GFx::Value type;
            uiMovie->asMovieRoot->CreateString(std::addressof(type), entry.type.c_str());
            item.SetMember("type", type);
            item.SetMember("count", Scaleform::GFx::Value(entry.count));
            item.SetMember("status", Scaleform::GFx::Value(entry.status));
            item.SetMember("equipped", Scaleform::GFx::Value(entry.equipped));
            Scaleform::GFx::Value iconLibrary;
            uiMovie->asMovieRoot->CreateString(std::addressof(iconLibrary), entry.iconLibrary.c_str());
            item.SetMember("iconLibrary", iconLibrary);
            if (ReadLogLevel() >= static_cast<int>(LogLevel::Debug)) Log("FUSION_ROW form=" + std::to_string(entry.formID) + " id=" + std::to_string(entry.instanceKey) +
                " source=" + (entry.fusionKey.empty() ? "basic" : entry.fusionKey.substr(0,entry.fusionKey.starts_with("fhr:") ? 4 : 48)) +
                " keyHash=" + std::to_string(std::hash<std::string>{}(entry.fusionKey)));
            if (!entry.fusionKey.empty()) {
                std::string pixels;
                if (!Fusion::Read(entry.fusionKey, pixels)) {
                    fusionPending_.push_back(static_cast<std::size_t>(&entry - entries_.data()));
                } else if (!pixels.empty()) {
                    Scaleform::GFx::Value image;
                    uiMovie->asMovieRoot->CreateString(&image, pixels.c_str());
                    item.SetMember("fusionRuns", image);
                    ++readyIcons;
                }
            }
            Scaleform::GFx::Value iconClass;
            uiMovie->asMovieRoot->CreateString(std::addressof(iconClass), entry.iconClass.c_str());
            item.SetMember("iconClass", iconClass);
            Scaleform::GFx::Value iconCategory;
            uiMovie->asMovieRoot->CreateString(std::addressof(iconCategory), entry.iconCategory.c_str());
            item.SetMember("iconCategory", iconCategory);
            Scaleform::GFx::Value fallbackIconType;
            uiMovie->asMovieRoot->CreateString(std::addressof(fallbackIconType), entry.iconCategory.c_str());
            item.SetMember("fallbackIconType", fallbackIconType);
            item.SetMember("useCount", Scaleform::GFx::Value(entry.useCount));
            items.PushBack(item);
        }
        uiMovie->CreateObject(std::addressof(snapshot));
        snapshot.SetMember("items", items);
        snapshot.SetMember("categoryIndex", Scaleform::GFx::Value(categoryIndex_));
        snapshot.SetMember("selectedIndex", Scaleform::GFx::Value(selectedIndex_));
        snapshot.SetMember("focusSource", Scaleform::GFx::Value(focusSource_));
        snapshot.SetMember("iconMode", Scaleform::GFx::Value(iconMode));
        snapshot.SetMember("showItemInnerName", Scaleform::GFx::Value(showItemInnerName));
        snapshot.SetMember("mascotEnabled", Scaleform::GFx::Value(mascotEnabled));

        Scaleform::GFx::Value theme;
        uiMovie->CreateObject(std::addressof(theme));
        theme.SetMember("mode", Scaleform::GFx::Value(themeSettings.mode));
        theme.SetMember("preset", Scaleform::GFx::Value(themeSettings.preset));
        theme.SetMember("r", Scaleform::GFx::Value(themeSettings.r));
        theme.SetMember("g", Scaleform::GFx::Value(themeSettings.g));
        theme.SetMember("b", Scaleform::GFx::Value(themeSettings.b));
        snapshot.SetMember("theme", theme);

        Scaleform::GFx::Value layout;
        uiMovie->CreateObject(std::addressof(layout));
        layout.SetMember("editorMode", Scaleform::GFx::Value(layoutSettings.editorMode));
        layout.SetMember("refreshSeconds", Scaleform::GFx::Value(layoutSettings.refreshSeconds));
        const auto& source = layoutSettings.skyuiLike16x9;
        Scaleform::GFx::Value currentLayout;
        uiMovie->CreateObject(std::addressof(currentLayout));
        currentLayout.SetMember("editorMode", Scaleform::GFx::Value(layoutSettings.editorMode));
        currentLayout.SetMember("refreshSeconds", Scaleform::GFx::Value(layoutSettings.refreshSeconds));
        const auto setFloat = [&](const char* key, float value) {
            currentLayout.SetMember(key, Scaleform::GFx::Value(value));
        };
        setFloat("panelX", source.panelX);
        setFloat("panelY", source.panelY);
        setFloat("panelScale", source.panelScale);
        setFloat("width", source.width);
        setFloat("height", source.height);
        setFloat("contentX", source.contentX);
        setFloat("contentY", source.contentY);
        setFloat("contentScaleX", source.contentScaleX);
        setFloat("contentScaleY", source.contentScaleY);
        setFloat("titleBlockX", source.titleBlockX);
        setFloat("titleBlockY", source.titleBlockY);
        setFloat("categoryBlockX", source.categoryBlockX);
        setFloat("categoryBlockY", source.categoryBlockY);
        setFloat("headerBlockX", source.headerBlockX);
        setFloat("headerBlockY", source.headerBlockY);
        setFloat("listBlockX", source.listBlockX);
        setFloat("listBlockY", source.listBlockY);
        setFloat("footerBlockX", source.footerBlockX);
        setFloat("footerBlockY", source.footerBlockY);
        setFloat("titleX", source.titleX);
        setFloat("titleY", source.titleY);
        setFloat("titleFontSize", source.titleFontSize);
        setFloat("categoryX", source.categoryX);
        setFloat("categoryY", source.categoryY);
        setFloat("categoryStep", source.categoryStep);
        setFloat("categoryWidth", source.categoryWidth);
        setFloat("categoryFontSize", source.categoryFontSize);
        setFloat("categoryHitX", source.categoryHitX);
        setFloat("categoryHitY", source.categoryHitY);
        setFloat("categoryHitWidth", source.categoryHitWidth);
        setFloat("categoryHitHeight", source.categoryHitHeight);
        setFloat("headerY", source.headerY);
        setFloat("headerNameX", source.headerNameX);
        setFloat("headerHotkeyX", source.headerHotkeyX);
        setFloat("headerQuantityX", source.headerQuantityX);
        setFloat("headerFontSize", source.headerFontSize);
        setFloat("listX", source.listX);
        setFloat("listTop", source.listTop);
        setFloat("rowHeight", source.rowHeight);
        setFloat("rowWidth", source.rowWidth);
        setFloat("rowIconX", source.rowIconX);
        setFloat("rowIconY", source.rowIconY);
        setFloat("rowIconScale", source.rowIconScale);
        setFloat("rowTextBlockY", source.rowTextBlockY);
        setFloat("rowNameX", source.rowNameX);
        setFloat("rowNameY", source.rowNameY);
        setFloat("rowNameWidth", source.rowNameWidth);
        setFloat("rowFontSize", source.rowFontSize);
        setFloat("nameScrollDelay", source.nameScrollDelay);
        setFloat("nameScrollSpeed", source.nameScrollSpeed);
        setFloat("nameScrollEndPause", source.nameScrollEndPause);
        setFloat("focusFrameX", source.focusFrameX);
        setFloat("focusFrameY", source.focusFrameY);
        setFloat("focusFrameWidth", source.focusFrameWidth);
        setFloat("focusFrameHeight", source.focusFrameHeight);
        setFloat("focusFrameThickness", source.focusFrameThickness);
        setFloat("focusFrameAlpha", source.focusFrameAlpha);
        setFloat("rowHotkeyX", source.rowHotkeyX);
        setFloat("rowHotkeyY", source.rowHotkeyY);
        setFloat("rowHotkeyWidth", source.rowHotkeyWidth);
        setFloat("rowHotkeyHeight", source.rowHotkeyHeight);
        setFloat("rowHotkeyScale", source.rowHotkeyScale);
        setFloat("rowHotkeyTextY", source.rowHotkeyTextY);
        setFloat("rowHotkeyFontSize", source.rowHotkeyFontSize);
        setFloat("rowQuantityX", source.rowQuantityX);
        setFloat("rowQuantityY", source.rowQuantityY);
        setFloat("rowQuantityWidth", source.rowQuantityWidth);
        setFloat("rowQuantityFontSize", source.rowQuantityFontSize);
        setFloat("scrollbarX", source.scrollbarX);
        setFloat("scrollbarY", source.scrollbarY);
        setFloat("scrollbarWidth", source.scrollbarWidth);
        setFloat("scrollbarHeight", source.scrollbarHeight);
        setFloat("scrollbarThumbMinHeight", source.scrollbarThumbMinHeight);
        setFloat("footerX", source.footerX);
        setFloat("footerY", source.footerY);
        setFloat("footerWidth", source.footerWidth);
        setFloat("footerHeight", source.footerHeight);
        setFloat("footerKey1X", source.footerKey1X);
        setFloat("footerKey1Y", source.footerKey1Y);
        setFloat("footerKey2X", source.footerKey2X);
        setFloat("footerKey2Y", source.footerKey2Y);
        setFloat("footerKey1TextY", source.footerKey1TextY);
        setFloat("footerKey2TextY", source.footerKey2TextY);
        setFloat("footerLabel1X", source.footerLabel1X);
        setFloat("footerLabel1Y", source.footerLabel1Y);
        setFloat("footerLabel2X", source.footerLabel2X);
        setFloat("footerLabel2Y", source.footerLabel2Y);
        setFloat("footerDividerX", source.footerDividerX);
        setFloat("footerDividerY", source.footerDividerY);
        setFloat("footerDividerHeight", source.footerDividerHeight);
        setFloat("footerKeyGap", source.footerKeyGap);
        setFloat("footerKeyWidth", source.footerKeyWidth);
        setFloat("footerKeyHeight", source.footerKeyHeight);
        setFloat("footerKeyScale", source.footerKeyScale);
        setFloat("footerKeyTextY", source.footerKeyTextY);
        setFloat("footerLabelXOffset", source.footerLabelXOffset);
        setFloat("footerLabelY", source.footerLabelY);
        setFloat("footerBottomLineY", source.footerBottomLineY);
        setFloat("footerDetailY", source.footerDetailY);
        setFloat("footerKeyFontSize", source.footerKeyFontSize);
        setFloat("footerLabelFontSize", source.footerLabelFontSize);
        setFloat("topMicroFontSize", source.topMicroFontSize);
        setFloat("topMicroAlpha", source.topMicroAlpha);
        setFloat("footerDetailFontSize", source.footerDetailFontSize);
        setFloat("footerDetailAlpha", source.footerDetailAlpha);
        setFloat("borderAlpha", source.borderAlpha);
        setFloat("outerHorizontalAlpha", source.outerHorizontalAlpha);
        setFloat("outerVerticalAlpha", source.outerVerticalAlpha);
        setFloat("innerHorizontalAlpha", source.innerHorizontalAlpha);
        setFloat("innerVerticalAlpha", source.innerVerticalAlpha);
        setFloat("frameCornerRadius", source.frameCornerRadius);
        setFloat("backgroundAlpha", source.backgroundAlpha);
        setFloat("rowAlpha", source.rowAlpha);
        setFloat("dividerAlpha", source.dividerAlpha);
        setFloat("scanlineAlpha", source.scanlineAlpha);
        setFloat("silhouetteAlpha", source.silhouetteAlpha);
        setFloat("silhouetteX", source.silhouetteX);
        setFloat("silhouetteY", source.silhouetteY);
        setFloat("silhouetteScale", source.silhouetteScale);
        setFloat("mascotBackdropX", source.mascotBackdropX);
        setFloat("mascotBackdropY", source.mascotBackdropY);
        setFloat("mascotBackdropScale", source.mascotBackdropScale);
        setFloat("mascotBackdropAlpha", source.mascotBackdropAlpha);

        Scaleform::GFx::Value mascots;
        uiMovie->CreateArray(std::addressof(mascots));
        for (std::size_t i = 0; i < source.mascots.size(); ++i) {
            Scaleform::GFx::Value mascot;
            uiMovie->CreateObject(std::addressof(mascot));
            mascot.SetMember("group", Scaleform::GFx::Value(MASCOT_SERIES_NAMES[i].data()));
            mascot.SetMember("x", Scaleform::GFx::Value(source.mascots[i].x));
            mascot.SetMember("y", Scaleform::GFx::Value(source.mascots[i].y));
            mascot.SetMember("scale", Scaleform::GFx::Value(source.mascots[i].scale));
            mascot.SetMember("rotation", Scaleform::GFx::Value(source.mascots[i].rotation));
            mascot.SetMember("alpha", Scaleform::GFx::Value(source.mascots[i].alpha));
            mascots.PushBack(mascot);
        }
        currentLayout.SetMember("mascots", mascots);
        layout.SetMember("current", currentLayout);
        snapshot.SetMember("layout", layout);
        ScopedMenuProfile apply{ "apply-snapshot" };
        const bool invoked = uiMovie->Invoke("root1.Menu_mc.ApplySnapshot", nullptr, std::addressof(snapshot), 1);
        if (!invoked) fusionPending_.clear();
        fusionPoll_ = 0;
        fusionDeadline_ = GetTickCount64() + 15000;
        Log(std::string("FUSION_ICON api=") + Fusion::Status() + " cached=" + std::to_string(readyIcons) +
            " pending=" + std::to_string(fusionPending_.size()) + " invoke=" + std::to_string(invoked));
        if (invoked) {
            snapshotCacheValid_ = true;
            lastCategory_ = categoryIndex_;
            lastSelected_ = selectedIndex_;
            lastEntryHash_ = entryHash;
        }
        Log("SNAPSHOT_PUSH entries=" + std::to_string(entries_.size()) +
            " category=" + std::to_string(categoryIndex_) +
            " selected=" + std::to_string(selectedIndex_) +
            " invoke=" + std::to_string(invoked ? 1 : 0));
    }

    void FavoritesMenu::PollFusionIcons()
    {
        const auto now = GetTickCount64();
        if (now >= fusionDeadline_) {
            Log("FUSION_ICON timeout pending=" + std::to_string(fusionPending_.size()));
            fusionPending_.clear();
            return;
        }
        if (now < fusionPoll_) return;
        fusionPoll_ = now + 32;
        if (auto* main = RE::Main::GetSingleton(); main && main->freezeTime) Fusion::PumpPaused();
        const auto revision = Fusion::Revision();
        if (revision == fusionRevision_) return;
        fusionRevision_ = revision;
        // Indices refer to the exact items array sent to this movie, before category filtering.
        std::erase_if(fusionPending_, [&](std::size_t index) {
            if (index >= entries_.size()) return true;
            const auto& entry = entries_[index];
            std::string pixels;
            if (!Fusion::Read(entry.fusionKey, pixels)) return false;
            bool applied = false;
            if (!pixels.empty()) {
                Scaleform::GFx::Value args[2];
                args[0] = Scaleform::GFx::Value(static_cast<std::uint32_t>(index));
                uiMovie->asMovieRoot->CreateString(&args[1], pixels.c_str());
                applied = uiMovie->Invoke("root1.Menu_mc.ApplyFusionIcon", nullptr, args, 2);
            }
            Log("FUSION_ICON form=" + std::to_string(entry.formID) + " outlineBytes=" +
                std::to_string(pixels.size()) + " invoke=" + std::to_string(applied));
            return true;
        });
    }

    void FavoritesMenu::BeginSession()
    {
        if (sessionActive_) {
            return;
        }
        sessionActive_ = true;
        sessionID_ = ++g_menuSessionCounter;
        snapshotCacheValid_ = false;
        Log("MENU_SESSION_START id=" + std::to_string(sessionID_));
        SetGameplayHandlersEnabled(false);
        auto* timer = RE::BSTimer::GetSingleton();
        auto* main = RE::Main::GetSingleton();
        if (!timeCaptured_) {
            previousTimeMultiplier_ = RE::BSTimer::QGlobalTimeMultiplier();
            previousFreezeTime_ = main ? main->freezeTime : false;
            timeCaptured_ = true;
        }
        const auto configuredScale = ReadSlowMotionScale();
        if (configuredScale <= 0.0001F) {
            if (main) {
                main->freezeTime = true;
            }
            if (timer) {
                timer->SetGlobalTimeMultiplier(0.0F, true);
            }
            Log("session started; time mode=freeze scale=0");
        } else {
            if (main) {
                main->freezeTime = previousFreezeTime_;
            }
            if (timer) {
                const auto previous = previousTimeMultiplier_ > 0.0F ? previousTimeMultiplier_ : 1.0F;
                const auto target = std::min(previous, configuredScale);
                timer->SetGlobalTimeMultiplier(target, true);
            }
            Log("session started; time mode=slow scale=" + std::to_string(configuredScale));
        }
    }

    void FavoritesMenu::EndSession()
    {
        if (!sessionActive_ && !timeCaptured_) {
            return;
        }
        fusionPending_.clear();
        sessionActive_ = false;
        SetGameplayHandlersEnabled(true);
        if (timeCaptured_) {
            if (auto* timer = RE::BSTimer::GetSingleton()) {
                timer->SetGlobalTimeMultiplier(
                    previousTimeMultiplier_ > 0.0F ? previousTimeMultiplier_ : 1.0F,
                    true);
            }
            if (auto* main = RE::Main::GetSingleton()) {
                main->freezeTime = previousFreezeTime_;
            }
            timeCaptured_ = false;
        }
        Log("MENU_SESSION_END id=" + std::to_string(sessionID_));
        Log("session ended; time restored");
    }

    void FavoritesMenu::RequestPause()
    {
        // The favorites menu owns the close input. ESC closes this menu only;
        // it must not open the native pause menu as a side effect.
        Close();
    }

    RE::IMenu* FavoritesMenu::Create(const RE::UIMessage&)
    {
        return new FavoritesMenu();
    }

    void FavoritesMenu::Register()
    {
        if (g_registered) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->GetMenu(MenuName())) {
            Log("MENU_REGISTER skipped ui-missing-or-name-already-present");
            return;
        }
        ui->RegisterMenu(MENU_NAME.data(), Create);
        if (!g_vanillaMenuSinkRegistered) {
            ui->RegisterSink<RE::MenuOpenCloseEvent>(std::addressof(g_vanillaMenuSink));
            g_vanillaMenuSinkRegistered = true;
            Log("vanilla FavoritesMenu open-close sink registered");
        }
        g_registered = true;
        Log("menu registered");
    }

    void FavoritesMenu::RegisterInput()
    {
        if (g_inputRegistrationStarted.exchange(true)) {
            return;
        }
        std::thread([] {
            Log("INPUT_REGISTRATION_THREAD started");
            std::uint32_t attempt = 0;
            for (;;) {
                if (!g_menuInputRegistered.load()) {
                    if (auto* controls = RE::MenuControls::GetSingleton()) {
                        controls->handlers.insert(controls->handlers.begin(), std::addressof(g_openInputHandler));
                        g_menuInputRegistered = true;
                        Log("Favorites input handler registered at front of MenuControls");
                    }
                }
                if (!g_playerInputRegistered.load()) {
                    if (auto* controls = RE::PlayerControls::GetSingleton()) {
                        g_playerInputHandler = new OpenPlayerInputHandler(controls->data);
                        controls->RegisterHandler(g_playerInputHandler);
                        for (auto it = controls->handlers.begin(); it != controls->handlers.end(); ++it) {
                            if (*it == g_playerInputHandler) {
                                controls->handlers.erase(it);
                                controls->handlers.insert(controls->handlers.begin(), g_playerInputHandler);
                                break;
                            }
                        }
                        g_playerInputRegistered = true;
                        Log("Favorites player input handler registered at front of PlayerControls");
                    }
                }
                if (g_menuInputRegistered.load() && g_playerInputRegistered.load()) {
                    Log("INPUT_REGISTRATION_THREAD complete");
                    return;
                }
                Sleep(100);
                ++attempt;
                if ((attempt % 600) == 0) {
                    Log("INPUT_REGISTRATION_THREAD still-waiting-for-game-input-singletons");
                }
            }
        }).detach();
    }

    void FavoritesMenu::InstallFavoritesInputHook()
    {
        InstallPipboyNativeInputHook();
        if (!g_exclusiveInputHookInstalled) {
            REL::Relocation<std::uintptr_t> menuVtable{ RE::VTABLE::MenuControls[0] };
            REL::Relocation<std::uintptr_t> playerVtable{ RE::VTABLE::PlayerControls[0] };
            g_originalMenuInputProcessing = reinterpret_cast<InputProcessing_t>(
                menuVtable.write_vfunc(0, MenuInputProcessingHook));
            g_originalPlayerInputProcessing = reinterpret_cast<InputProcessing_t>(
                playerVtable.write_vfunc(0, PlayerInputProcessingHook));
            g_exclusiveInputHookInstalled = true;
            Log("exclusive input hooks installed before MenuControls/PlayerControls dispatch");
        }
        if (g_favoritesHookInstalled) {
            return;
        }
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::FavoritesManager[1] };
        g_originalFavoritesShouldHandleEvent = reinterpret_cast<FavoritesShouldHandleEvent_t>(
            vtable.write_vfunc(1, FavoritesManagerShouldHandleEventHook));
        g_favoritesHookInstalled = true;
        Log("vanilla FavoritesManager input hook installed");
    }

    void FavoritesMenu::Open()
    {
        Register();
        if (IsOpen() || g_customOpenRequested.load()) {
            return;
        }
        const auto reason = GameplayFavoritesBlockReason();
        if (!reason.empty()) {
            Log("MENU_OPEN rejected context=" + reason);
            return;
        }
        g_customOpenRequested = true;
        CloseVanillaFavoritesMenu();
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            Log("MENU_OPEN queue-show");
            queue->AddMessage(MenuName(), RE::UI_MESSAGE_TYPE::kShow);
        } else {
            g_customOpenRequested = false;
            Log("MENU_OPEN failed message-queue-missing");
        }
    }

    void FavoritesMenu::Close()
    {
        if (!IsOpen() || g_closeQueued.exchange(true)) {
            return;
        }
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            Log("MENU_CLOSE queue-hide");
            queue->AddMessage(MenuName(), RE::UI_MESSAGE_TYPE::kHide);
        }
    }

    bool FavoritesMenu::IsOpen()
    {
        auto* ui = RE::UI::GetSingleton();
        return ui && ui->GetMenuOpen(MenuName());
    }

    void FavoritesMenu::RefreshSnapshotIfOpen()
    {
        if (g_menu && IsOpen()) {
            g_menu->PushSnapshot();
        }
    }

    void FavoritesMenu::HandlePlayerButton(const RE::ButtonEvent* a_event)
    {
        if (g_menu && IsOpen() && a_event) {
            g_menu->OnButtonEvent(a_event);
        }
    }

    void FavoritesMenu::HandlePlayerThumbstick(const RE::ThumbstickEvent* a_event)
    {
        if (g_menu && IsOpen() && a_event) {
            g_menu->OnThumbstickEvent(a_event);
        }
    }
}
