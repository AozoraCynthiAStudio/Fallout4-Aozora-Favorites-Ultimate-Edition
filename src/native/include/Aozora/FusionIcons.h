#pragma once
#include <cstdint>
#include <string>
#include <string_view>
namespace RE { class TESBoundObject; class ExtraDataList; }

namespace Aozora::SWF::Fusion {
    bool HasHud();
    const char* Status();
    std::string Request(RE::TESBoundObject& item, const RE::ExtraDataList* extra);
    bool Read(const std::string& key, std::string& pixels);
    std::uint64_t Revision();
    void PumpPaused();
}
