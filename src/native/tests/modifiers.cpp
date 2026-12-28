#include "Aozora/ShortcutModifiers.h"
using State = Aozora::SWF::ShortcutModifiers;
using R = State::Receiver;
constexpr bool testModifiers(bool ctrl, bool shift, R first, R second)
{
    State state;
    int a{}, b{};
    const bool chord = ctrl || shift;
    // The modifier state changes between receivers and before release.
    if (!state.Observe(49,&a,first,true,ctrl,shift) || state.Modified(49)!=chord) return false;
    if (state.Observe(49,&a,second,true,!ctrl,!shift) || state.Modified(49)!=chord) return false;
    state.Observe(50,&b,first,true,!chord,false);
    if (state.Modified(50)==chord || state.Modified(49)!=chord) return false;
    state.Observe(49,&a,first,false,false,false);
    state.Observe(49,&a,second,false,false,false);
    if (state.Modified(49)!=chord) return false;
    // A new unmodified press, including after a missing release.
    state.Observe(49,&a,first,true,false,false);
    state.Observe(50,&b,first,true,false,false);
    return !state.Modified(49) && !state.Modified(50) && !state.Modified(~0u);
}
static_assert(testModifiers(false,false,R::Menu,R::Player));
static_assert(testModifiers(true,false,R::Menu,R::Player));
static_assert(testModifiers(false,true,R::Player,R::Menu));
static_assert(testModifiers(true,true,R::Player,R::Menu));
