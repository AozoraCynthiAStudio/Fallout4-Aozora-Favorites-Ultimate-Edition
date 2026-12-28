#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Aozora::SWF::Selection
{
    struct Stack {
        std::uint32_t index;
        std::uint32_t count;
        std::uint64_t key;
        std::string name;
        bool equipped;
    };
    struct Result {
        std::uint32_t index{UINT32_MAX};
        std::uint32_t count{};
        std::uint64_t key{};
        bool group{};
        const char* reason{"empty"};
        explicit operator bool() const { return index != UINT32_MAX; }
    };

    // FallUI auto-tagging can prepend a category to the UI copy only.
    // Never discard a prefix from the actual inventory name.
    inline std::string_view WithoutSortTag(std::string_view name)
    {
        if (!name.starts_with('[')) return name;
        const auto end = name.find(']');
        if (end < 2 || end > 65 || name.find_first_of("[\r\n", 1) < end) return name;
        const auto text = name.find_first_not_of(" \t", end + 1);
        if (text == std::string_view::npos || text == end + 1) return name;
        return name.substr(text);
    }

    // An explicit Pip-Boy row can span multiple stacks. Only treat it as a group
    // if all live members share one signature and the displayed total agrees.
    inline Result Resolve(const std::vector<Stack>& live, const std::vector<std::uint32_t>& ids,
        const std::string& label, std::uint32_t total, bool equipment, bool nativeRow = false)
    {
        auto reject = [](const char* why) { Result r; r.reason = why; return r; };
        if (live.empty()) return reject("no-live-stacks");
        // A cosmetic difference is safe only with native StackIDs and a known total.
        const std::string_view uiName = !ids.empty() && total ? WithoutSortTag(label) : std::string_view(label);
        auto named = [&](const Stack& s, std::uint32_t n) {
            if (label.empty() || s.name.empty()) return false;
            if (label == s.name || uiName == s.name) return true;
            if (n <= 1) return false;
            const auto counted = s.name + " (" + std::to_string(n) + ")";
            return label == counted || uiName == counted;
        };
        // With no node array, accept a merged row only when ALL its named copies
        // agree on the configuration and account for the entire visible quantity.
        if (ids.empty() && equipment && total > 1 && !label.empty()) {
            std::vector<std::uint32_t> same;
            for (const auto& s : live) if (named(s, total)) same.push_back(s.index);
            if (same.size() > 1) {
                const auto merged = Resolve(live,same,label,total,equipment);
                if (merged) return merged;
            }
        }
        Result result;
        unsigned used = 0;
        for (const auto& s : live) {
            if (ids.empty()) {
                if (!named(s,s.count) || (total && s.count != total)) continue;
                if (used) return reject("ambiguous-display");
            } else if (std::find(ids.begin(),ids.end(),s.index) == ids.end()) continue;
            if (!s.count || s.count > UINT32_MAX - result.count) return reject("bad-count");
            // An independently resolved Pip-Boy node supplies form, stack indices and total.
            // The UI may localize or tag its label. Never relax checks on the fallback path.
            if (!(nativeRow && total && !ids.empty()) && !label.empty() &&
                !named(s, total ? total : s.count)) return reject("name-mismatch");
            if (equipment && !s.key) return reject("missing-signature");
            if (used && s.key != result.key) return reject("mixed-configurations");
            if (!used || s.equipped) result.index = s.index;
            result.count += s.count;
            result.key = s.key;
            ++used;
        }
        if (!used || (!ids.empty() && ids.size()!=used)) return reject("incomplete-row");
        if (total && total != result.count) return reject("quantity-mismatch");
        if (used > 1 && (!total || !equipment || !result.key)) return reject("unverified-group");
        if (result.key && std::count_if(live.begin(),live.end(),[&](const auto& s) {
            return s.key == result.key;
        }) != used) return reject("signature-outside-row");
        result.group = equipment && result.count > 1;
        result.reason = ids.empty() ? "unique-display" : used > 1 ? "group" : "exact";
        return result;
    }
}
