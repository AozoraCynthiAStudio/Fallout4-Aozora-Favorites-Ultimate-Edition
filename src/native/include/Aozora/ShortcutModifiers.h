#pragma once

namespace Aozora::SWF
{
    struct ShortcutModifiers
    {
        enum class Receiver { Menu, Player };
        struct Key {
            const void* firstEvent{};
            Receiver firstReceiver{};
            bool modified{};
        };
        Key keys[256]{};

        // Both receivers may see the same unconsumed press. Sample only once.
        // A new down replaces stale state even if a release was missed.
        constexpr bool Observe(unsigned code, const void* event, Receiver receiver,
            bool fresh, bool ctrl, bool shift)
        {
            if (code >= 256) return false;
            auto& key = keys[code];
            if (!fresh || (key.firstEvent == event && key.firstReceiver != receiver)) {
                key.firstEvent = nullptr;
                return false;
            }
            key = { event, receiver, ctrl || shift };
            return true;
        }

        constexpr bool Modified(unsigned code) const
        {
            return code < 256 && keys[code].modified;
        }
    };
}
