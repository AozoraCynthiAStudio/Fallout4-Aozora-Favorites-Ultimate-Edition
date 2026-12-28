#pragma once
#include <cstdint>
#include <vector>

namespace Aozora::SWF::Workshop
{
    // Local to ONE workbench visit. Addresses are only compared, never followed or saved.
    struct Row {
        std::uint32_t form;
        std::uint64_t key;
        std::uintptr_t stack;
        std::uintptr_t extra;
        std::int32_t count;
    };

    inline std::uint64_t Successor(const std::vector<Row>& before, const std::vector<Row>& after,
        std::uint32_t form, std::uint64_t key)
    {
        const Row* original = nullptr;
        if (!key) return 0;
        for (const auto& row : before) {
            if (row.form != form || row.key != key) continue;
            if (original) return 0;
            original = &row;
        }
        if (!original || !original->stack || !original->extra || original->count != 1) return 0;
        const Row* next = nullptr;
        for (const auto& row : after) {
            if (row.form != form) continue;
            if (row.key == key) return 0; // Original signature remains. Do not take a split copy.
            if (row.stack != original->stack || row.extra != original->extra) continue;
            if (next || row.count != 1) return 0;
            next = &row;
        }
        if (!next || !next->key) return 0;
        for (const auto& row : before)
            if (row.form == form && row.key == next->key) return 0;
        for (const auto& row : after)
            if (&row != next && row.form == form && row.key == next->key) return 0;
        return next->key;
    }
}
