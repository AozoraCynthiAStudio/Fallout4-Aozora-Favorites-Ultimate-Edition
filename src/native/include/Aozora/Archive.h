#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>
#include <utility>

namespace Aozora::SWF::Archive
{
    constexpr std::uint32_t none = UINT32_MAX;
    constexpr std::uint32_t maxBytes = 64u * 1024 * 1024;
    constexpr std::uint32_t version = 1;
    // formID is a runtime cache only. The filename/local pair survives missing plugins.
    // The stable, monotonic ID also supplies the initial sort order.
    struct Row {
        std::uint32_t formID{};
        std::uint64_t instanceKey{};
        std::uint32_t hotkeySlot{none};
        std::uint32_t id{};
        std::uint32_t uses{};
        std::uint32_t local{};
        std::string plugin, type, name, category, library, icon;
    };
    constexpr std::uint64_t Token(std::uint32_t generation, std::uint32_t id) noexcept
    {
        return (static_cast<std::uint64_t>(generation) << 32) | id;
    }

    inline Row* Lookup(std::vector<Row>& rows, std::uint32_t generation,
        std::uint32_t form, std::uint64_t token)
    {
        if ((token >> 32) != generation) return nullptr;
        for (auto& row : rows)
            if (row.formID == form && Token(generation, row.id) == token) return &row;
        return nullptr;
    }

    enum class Status : std::uint32_t { Ready, Empty, Away, Uncertain, Missing };
    inline Status Classify(bool source, bool aid, bool match, std::uint32_t total)
    {
        if (!source) return Status::Missing;
        if (match) return Status::Ready;
        if (aid && !total) return Status::Empty;
        return total ? Status::Uncertain : Status::Away;
    }
    inline void Bind(std::vector<Row>& rows, Row& target, std::uint32_t slot, bool toggle)
    {
        if (slot >= 12) return;
        const bool clear = toggle && target.hotkeySlot == slot;
        for (auto& row : rows) if (row.hotkeySlot == slot) row.hotkeySlot = none;
        if (!clear) target.hotkeySlot = slot;
    }

    // Windows x64, fixed-width little-endian integers, length-prefixed UTF-8.
    using Buffer = std::vector<std::uint8_t>;
    inline bool Encode(const std::vector<Row>& rows, std::uint32_t next, Buffer& out)
    {
        out.clear();
        auto put = [&](auto v) {
            const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
            out.insert(out.end(), p, p + sizeof(v));
        };
        put(next);
        put(static_cast<std::uint32_t>(rows.size()));
        for (const auto& row : rows) {
            put(row.id); put(row.local); put(row.instanceKey); put(row.hotkeySlot); put(row.uses);
            for (auto* field : {&row.plugin,&row.type,&row.name,&row.category,&row.library,&row.icon}) {
                if (field->size() > 65535 || field->find('\0') != std::string::npos) return false;
                put(static_cast<std::uint16_t>(field->size()));
                out.insert(out.end(),field->begin(),field->end());
            }
            if (out.size() > maxBytes) return false;
        }
        return true;
    }

    inline bool Decode(std::span<const std::uint8_t> data, std::uint32_t& next, std::vector<Row>& out)
    {
        if (data.size() > maxBytes) return false;
        auto read = [&](auto& v) {
            if (data.size() < sizeof(v)) return false;
            std::memcpy(&v, data.data(), sizeof(v));
            data = data.subspan(sizeof(v));
            return true;
        };
        std::uint32_t candidate{}, count{};
        if (!read(candidate) || !candidate || !read(count) || count > data.size()/36) return false;
        std::vector<Row> rows;
        std::unordered_set<std::uint32_t> ids, slots;
        for (std::uint32_t i = 0; i < count; ++i) {
            Row row;
            if (!read(row.id) || !read(row.local) || !read(row.instanceKey) ||
                !read(row.hotkeySlot) || !read(row.uses)) return false;
            if (!row.id || row.id >= candidate || !ids.insert(row.id).second) return false;
            if (row.hotkeySlot != none && (row.hotkeySlot >= 12 || !slots.insert(row.hotkeySlot).second)) return false;
            for (auto* field : {&row.plugin,&row.type,&row.name,&row.category,&row.library,&row.icon}) {
                std::uint16_t size{};
                if (!read(size) || size > data.size()) return false;
                field->assign(reinterpret_cast<const char*>(data.data()), size);
                if (field->find('\0') != std::string::npos) return false;
                data = data.subspan(size);
            }
            if (row.type != "WEAP" && row.type != "ARMO" && row.type != "ALCH" && row.type != "OTHER") return false;
            if ((row.type == "WEAP" || row.type == "ARMO") != (row.instanceKey != 0)) return false;
            if (!row.plugin.empty() && row.local > 0xffffffu) return false;
            rows.push_back(std::move(row));
        }
        if (!data.empty()) return false;
        out = std::move(rows);
        next = candidate;
        return true;
    }
}
