#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>

namespace Aozora::SWF
{
    // One inventory baseline per form, shared by menu and hotkeys.
    struct ConsumptionWindow
    {
        static constexpr std::uint64_t lifetimeMs = 5000;
        std::uint64_t token{};
        std::uint32_t previous{};
        std::deque<std::uint64_t> deadlines;

        void submit(std::uint64_t record, std::uint32_t count, std::uint64_t now)
        {
            if (token != record) deadlines.clear();
            token = record;
            previous = count;
            deadlines.push_back(now + lifetimeMs);
        }

        struct Result { std::uint32_t credited{}, expired{}; };
        Result observe(std::uint32_t count, std::uint64_t now)
        {
            Result result;
            while (!deadlines.empty() && deadlines.front() < now) {
                deadlines.pop_front();
                ++result.expired;
            }
            // A single drop can settle several requests but cannot be reused.
            while (previous > count && !deadlines.empty()) {
                deadlines.pop_front();
                --previous;
                ++result.credited;
            }
            previous = count;
            return result;
        }
    };
}
