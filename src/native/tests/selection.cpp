#include "Aozora/Selection.h"
#include <cassert>
#include <iostream>
using namespace Aozora::SWF::Selection;
int main()
{
    const Stack a{0,2,11,"Scoped .44 Pistol",false};
    const Stack b{1,1,11,a.name,true};
    const Stack different{2,1,99,a.name,false};
    const Stack named{3,1,77,"Custom",false};
    const auto plain = a.name;
    const auto three = plain+" (3)";
    auto single=Resolve({{0,3,11,plain,false}},{0},three,3,true);
    assert(single && single.count==3 && single.group);
    auto group=Resolve({a,b,named},{0,1},three,3,true);
    assert(group && group.group && group.count==3 && group.index==1 && group.key==11);
    assert(Resolve({a,b},{1,0},plain,3,true).index==1);
    assert(Resolve({a,b},{},three,3,true).group);
    assert(Resolve({a,different},{0},plain,2,true).key==11);
    assert(Resolve({a,different},{2},plain,1,true).key==99);
    assert(!Resolve({a,different},{0,2},three,3,true));
    assert(!Resolve({a,b},{0},plain,2,true));
    assert(!Resolve({a,b},{1,0},plain,4,true));
    assert(!Resolve({a,b},{0,1},plain,0,true));
    assert(!Resolve({a,b},{0,0},plain,2,true));
    assert(!Resolve({a,b},{0,7},plain,3,true));
    assert(!Resolve({a,b},{0,1},"Custom",3,true));
    assert(!Resolve({a,b},{0,1},plain,3,false));
    assert(!Resolve({b,different},{},plain,1,true));
    assert(!Resolve({a,different},{},plain,3,true));
    assert(Resolve({named},{},named.name,1,true).index==3);
    assert(!Resolve({named},{},plain,1,true));
    assert(!Resolve({named},{3},named.name,2,true));
    assert(!Resolve({},{},plain,1,true));
    assert(Resolve({{0,3,0,"Aid",false}},{0},"Aid",3,false).key==0);
    assert(Resolve({named},{3},"[Pistol] Custom",1,true));
    assert(!Resolve({named},{},"[Pistol] Custom",1,true));
    assert(!Resolve({named},{3},"[Pistol] Custom",0,true));
    assert(!Resolve({named},{3},"[Pistol] Custom II",1,true));
    assert(!Resolve({named},{3},"[Pistol] Custom",2,true));
    assert(!Resolve({named},{2},"[Pistol] Custom",1,true));
    assert(!Resolve({named},{3},"[Pistol]Custom",1,true));
    assert(!Resolve({{3,1,77,"[A] Custom",false}},{3},"[B] Custom",1,true));
    assert(Resolve({{0,6,0,"治疗针",false}},{0},"[Stimpak] 治疗针",6,false));
    const Stack leather{1,2,2022578997821584432ULL,"Vtaw - 律动短裙 [皮革] ◆",false};
    const Stack dress{0,1,15735075550656553952ULL,"Vtaw - 律动短裙",false};
    const auto selected=Resolve({dress,leather},{1},"[97Dress] Vtaw - 律动短裙 [皮革] ◆",2,true,true);
    assert(selected && selected.key==leather.key && selected.group && selected.count==2);
    assert(Resolve({dress,leather},{0},"[97Dress] Vtaw - 律动短裙",1,true,true).key==dress.key);
    assert(Resolve({dress,leather},{1},"<different localized name>",2,true,true).key==leather.key);
    assert(!Resolve({dress,leather},{1},"<different localized name>",2,true,false));
    assert(!Resolve({dress,leather},{0,1},"same title",3,true,true));
    assert(!Resolve({dress,leather},{1},"name",1,true,true));
    assert(!Resolve({dress,leather},{5},"name",2,true,true));
    assert(!Resolve({dress,leather},{1,1},"name",2,true,true));
    assert(!Resolve({dress,leather},{},"unverified",2,true,true));
    assert(!Resolve({a,b},{0},"unverified",2,true,true));
    assert(Resolve({a,b},{0,1},"localized",3,true,true).group);
    assert(!Resolve({{1,2,0,"broken",false}},{1},"broken",2,true,true));
    std::cout<<"42 selection checks passed\n";
}
