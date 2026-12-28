#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "F4SE/F4SE.h"

namespace Aozora::SWF
{
    struct FavoriteSnapshotEntry
    {
        std::uint32_t formID{ 0 };
        std::uint64_t instanceKey{ 0 };
        std::uint32_t hotkeySlot{ 0xFFFFFFFFu };
        std::string name;
        std::string type;
        std::uint32_t count{ 0 };
        std::uint32_t status{ 0 };
        bool equipped{ false };
        std::string iconLibrary;
        std::string iconClass;
        std::string fusionKey;
        std::string iconCategory;
        std::uint32_t useCount{ 0 };
    };

    void QueueWorkshopBoundary(bool opening);
    void NotifyPipboyAction(bool applied, bool hotkey);
    void InitializeStore();
    void RefreshStore();
    std::vector<FavoriteSnapshotEntry> Snapshot(bool requestIcons = false);
    void CaptureWeaponIdentity();
    struct PipboyMarker {
        std::uint32_t formID;
        std::string label;
        std::uint32_t slot;
        std::uint32_t stackIndex;
        std::uint32_t count;
        bool uniqueLabelCount;
        std::uint64_t signature;
    };
    std::vector<PipboyMarker> PipboyMarkers();
    void InstallAlchemyActionTraceHook();
    void InstallAlchemyEquipTraceHook();

    bool AddFavorite(std::uint32_t a_formID, std::uint64_t a_instanceKey = 0,
        std::uint32_t a_hotkeySlot = 0xFFFFFFFFu);
    struct PipboyChoice {
        std::uint32_t form{};
        std::uint32_t count{};
        std::string label;
        std::vector<std::uint32_t> indices;
        bool nativeRow{};
    };
    bool ApplyPipboySelection(const PipboyChoice& choice, std::uint32_t slot);
    bool RemoveFavorite(std::uint32_t a_formID, std::uint64_t a_instanceKey = 0);
    bool AssignHotkey(std::uint32_t a_formID, std::uint64_t a_instanceKey,
        std::uint32_t a_hotkeySlot);
    bool ActivateFavorite(std::uint32_t a_formID, std::uint64_t a_instanceKey = 0);
    bool HasHotkeySlot(std::uint32_t a_hotkeySlot);
    bool ActivateHotkeySlot(std::uint32_t a_hotkeySlot);

    void Save(const F4SE::SerializationInterface* a_interface);
    void Load(const F4SE::SerializationInterface* a_interface);
    void Revert(const F4SE::SerializationInterface* a_interface);
}
