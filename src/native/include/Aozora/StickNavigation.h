#pragma once

namespace Aozora::SWF
{
    struct StickNavigation
    {
        using Time = unsigned long long;
        enum Direction { Left = -2, Up = -1, None = 0, Down = 1, Right = 2 };
        Direction held{ None };
        Time nextRepeat{ 0 };

        constexpr bool Press(float horizontal, float vertical, Direction dir, Time now)
        {
            const float x = horizontal < 0 ? -horizontal : horizontal;
            const float y = vertical < 0 ? -vertical : vertical;
            if (dir == None || (x <= 0.30F && y <= 0.30F)) {
                *this = {};
                return false;
            }
            const bool category = dir == Left || dir == Right;
            const float major = category ? x : y;
            const float minor = category ? y : x;
            // Stop repeating as soon as the thumb eases off or drifts diagonally.
            if (held != dir || major < 0.45F || major < minor * 1.10F) nextRepeat = 0;
            if (major < (category ? 0.62F : 0.60F) || major < minor * 1.20F) return false;
            if (dir == held) {
                if (!category && !nextRepeat) nextRepeat = now + 360;
                return false;
            }
            // Allow a direct reversal, but keep axis changes behind the centre gate.
            if (held != None && dir != -held) return false;
            held = dir;
            nextRepeat = category ? 0 : now + 360;
            return true;
        }

        constexpr int Repeat(Time now)
        {
            if (!nextRepeat || now < nextRepeat) return 0;
            nextRepeat = now + 110;
            return static_cast<int>(held);
        }
    };
}
