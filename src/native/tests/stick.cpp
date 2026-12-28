#include "Aozora/StickNavigation.h"
using Stick = Aozora::SWF::StickNavigation;
constexpr bool testNavigation()
{
    Stick s;
    return !s.Press(.1F,.5F,Stick::Down,0)
        && !s.Press(.72F,.70F,Stick::Right,1)
        && s.Press(.62F,.1F,Stick::Right,2)
        && !s.Press(.8F,.1F,Stick::Right,3)
        && !s.Repeat(1000)
        && s.Press(-.7F,0,Stick::Left,1100)
        && !s.Press(0,.9F,Stick::Down,1150)
        && !s.Press(0,0,Stick::None,1200)
        && s.Press(0,.60F,Stick::Down,1300)
        && !s.Press(0,.60F,Stick::Down,1300)
        && !s.Press(0,.95F,Stick::Down,1550)
        && !s.Repeat(1659) && s.Repeat(1660)==1
        && !s.Repeat(1660) && !s.Repeat(1769) && s.Repeat(1770)==1
        && s.Repeat(2400)==1 && !s.Repeat(2401)
        && !s.Press(0,.4F,Stick::Down,2410) && !s.Repeat(3000)
        && s.Press(0,-1,Stick::Up,3100) && s.Repeat(3460)==-1
        && !s.Press(0,0,Stick::None,3461) && !s.Repeat(5000);
}
static_assert(testNavigation());
