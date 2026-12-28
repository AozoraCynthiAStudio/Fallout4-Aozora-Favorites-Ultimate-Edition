#include "Aozora/FusionIcons.h"
#include <vector>
#include "Aozora/FusionContours.h"
#include <atomic>
#include "F4SE/F4SE.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace Aozora::SWF::Fusion {
    namespace {
        // Binary contract from Bryant-21/fusion-framework-fo4 include/fusionframework/
        // ItemRender.h and icons/Raster.h. Only use the verified x64 release DLL.
        // Public C interface, Bryant-21/fusion-hud-fo4 include/fusionhud/Abi.h v1.
        struct HudIcon {
            std::uint32_t size, set, grid, count;
            const Run* runs;
            std::int32_t pending;
        };
        struct HudApi {
            std::uint32_t size, version;
            void (*preceding[12])();
            std::uint32_t (*key)(const void*,const void*,std::int32_t,char*,std::uint32_t);
            void (*icon)(const char*,std::uint32_t,HudIcon*);
            std::uint64_t (*revision)();
        };
        static_assert(offsetof(HudApi,key)==104 && sizeof(HudApi)==128 && sizeof(HudIcon)==32);
        const HudApi* Hud() {
            static const HudApi* api = []() -> const HudApi* {
                const auto dll=GetModuleHandleW(L"FusionHUD.dll");
                if (!dll) return nullptr;
                const auto get=reinterpret_cast<const HudApi*(*)()>(GetProcAddress(dll,"FUSIONHUD_GetApi"));
                const auto* h=get ? get() : nullptr;
                return h && h->size>=sizeof(HudApi) && h->version==1 && h->key && h->icon && h->revision ? h : nullptr;
            }();
            return api;
        }
        struct Lookup { bool known, pending; std::vector<Run> icon; };
        static_assert(sizeof(Run)==16 && sizeof(Lookup)==32 && offsetof(Lookup, icon)==8);
        static_assert(sizeof(std::string)==32 && _ITERATOR_DEBUG_LEVEL==0);
#ifndef _DLL
#error Fusion icon support requires shared MSVC runtime
#endif
        struct Api {
            std::string (*key)(RE::TESBoundObject&, const RE::ExtraDataList*, bool, bool){};
            Lookup (*find)(std::string_view, int){};
            std::uint64_t (*revision)(){};
            bool (*rendering)(){};
            void (*tick)(){};
            const char* status{"missing"};
        };
        Api Resolve() {
            const auto module = GetModuleHandleW(L"FusionFramework.dll");
            if (!module) return {};
            const auto base = reinterpret_cast<const unsigned char*>(module);
            const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            if (pe->FileHeader.TimeDateStamp != 0x6B2CC93E || pe->OptionalHeader.SizeOfImage != 0x813000)
                return Api{.status="unsupported-build"};
            Api a;
            a.key = reinterpret_cast<decltype(a.key)>(GetProcAddress(module,
                "?Key@itemrender@fusionframework@@YA?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@AEAVTESBoundObject@RE@@PEBVExtraDataList@6@_N2@Z"));
            a.find = reinterpret_cast<decltype(a.find)>(GetProcAddress(module,
                "?Find@itemrender@fusionframework@@YA?AULookup@12@V?$basic_string_view@DU?$char_traits@D@std@@@std@@H@Z"));
            a.revision = reinterpret_cast<decltype(a.revision)>(GetProcAddress(module,"?Revision@itemrender@fusionframework@@YA_KXZ"));
            a.rendering = reinterpret_cast<decltype(a.rendering)>(GetProcAddress(module,"?Rendering@itemrender@fusionframework@@YA_NXZ"));
            a.tick = reinterpret_cast<decltype(a.tick)>(GetProcAddress(module,"?Tick@itemrender@fusionframework@@YAXXZ"));
            if (!a.key || !a.find || !a.revision || !a.rendering || !a.tick)
                return Api{.status="missing-export"};
            a.status = "bound";
            return a;
        }
        const Api& Get() {
            static const Api api = Resolve(); // first sidebar open, after F4SE plugin loading
            return api;
        }
    }
    bool HasHud() { return Hud()!=nullptr; }
    const char* Status() { return Hud() ? "hud-v1" : Get().status; }
    std::uint64_t Revision() {
        if (const auto* hud=Hud()) return hud->revision();
        return Get().revision ? Get().revision() : 0;
    }
    std::string Request(RE::TESBoundObject& item, const RE::ExtraDataList* extra) {
        if (const auto* hud=Hud()) {
            char key[1024]{};
            const auto size=hud->key(&item,extra,1,key,sizeof(key));
            return size<sizeof(key) ? std::string(key,size) : std::string{};
        }
        return Get().key ? Get().key(item,extra,false,true) : std::string{};
    }
    bool Read(const std::string& key, std::string& pixels) {
        pixels.clear();
        if (key.empty()) return true;
        if (const auto* hud=Hud()) {
            HudIcon result{sizeof(HudIcon)};
            // Inventory category keys try the active art pack first, then the HUD glyph.
            const auto split=key.starts_with("fhu:") ? key.find('|') : std::string::npos;
            if (split==std::string::npos) hud->icon(key.c_str(),64,&result);
            else {
                hud->icon(key.substr(0,split).c_str(),64,&result);
                if (!result.count && !result.pending) {
                    result=HudIcon{sizeof(HudIcon)};
                    hud->icon(key.c_str()+split+1,64,&result);
                }
            }
            if ((result.set&2) && result.pending) return false;
            // The provider owns the returned span until the next call.
            if ((result.set&1) && result.grid==64 && result.runs && result.count<=4096)
                pixels=Contours({result.runs,result.count});
            return true;
        }
        if (!Get().find) return true;
        const auto result = Get().find(key,64);
        if (result.pending) return false;
        if (result.known) pixels=Contours(result.icon);
        return true;
    }
    void PumpPaused() {
        static std::atomic_bool queued{false};
        auto* tasks = F4SE::GetTaskInterface();
        if (!tasks || !Get().tick || !Get().rendering() || queued.exchange(true)) return;
        tasks->AddTask([] {
            if (Get().rendering()) Get().tick();
            queued.store(false);
        });
    }
}
