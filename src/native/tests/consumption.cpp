#include "Aozora/ConsumptionWindow.h"
#include <cassert>
#include <iostream>
using Aozora::SWF::ConsumptionWindow;
int main()
{
    ConsumptionWindow stim, water, jet;
    unsigned checks = 0;
    auto sample = [&](ConsumptionWindow& w, unsigned count, unsigned time, unsigned credit, unsigned expired, unsigned remaining) {
        auto r = w.observe(count,time);
        assert(r.credited == credit && r.expired == expired && w.deadlines.size() == remaining);
        ++checks;
    };
    stim.submit(1,20,0);
    sample(stim,20,850,0,0,1);
    sample(stim,19,1520,1,0,0);
    sample(stim,19,1620,0,0,0);
    stim.submit(1,12,2000);
    stim.submit(1,12,2968);
    sample(stim,11,3047,1,0,1);
    sample(stim,11,8000,0,1,0);
    jet.submit(3,10,0);
    sample(jet,10,5001,0,1,0);
    sample(jet,9,5100,0,0,0);
    for (int i=0;i<3;++i) water.submit(2,10,i*10);
    sample(water,7,100,3,0,0);
    water.submit(2,7,120);
    sample(water,6,130,1,0,0);
    water.submit(2,6,130);
    sample(water,5,150,1,0,0);
    water.submit(2,5,200);
    sample(water,8,250,0,0,1);
    sample(water,4,300,1,0,0);
    water.submit(2,4,400);
    water.submit(4,4,410);
    sample(water,2,500,1,0,0);
    water.submit(4,2,600);
    water.submit(4,2,900);
    sample(water,1,5650,1,1,0);
    water.submit(4,1,6000);
    sample(water,0,11000,1,0,0);
    water.submit(4,1,12000);
    sample(water,0,17001,0,1,0);
    std::cout << checks << " consumption scenarios passed\n";
}
