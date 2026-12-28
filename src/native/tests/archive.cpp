#include "Aozora/Archive.h"
#include <iostream>
#include <cstdlib>
using namespace Aozora::SWF::Archive;
unsigned checks = 0;
void check(bool ok)
{
    if (!ok) { std::cerr << "failed " << checks+1 << '\n'; std::exit(1); }
    ++checks;
}
int main()
{
    Row gun{0xfe012345,0x977712345678abcduLL,1,5,32,0x345,"Guns.esl","WEAP","测试枪A","Pistol","icons","gun"};
    Row aid{0x237,0,2,7,3,0x237,"Fallout4.esm","ALCH","Aid","Aid","",""};
    std::vector<Row> source{gun,aid}, rows;
    Buffer data, second;
    std::uint32_t next = 0;
    check(Encode(source,10,data));
    check(Decode(data,next,rows) && next == 10 && rows.size()==2);
    check(!rows[0].formID && rows[0].local==gun.local && rows[0].plugin==gun.plugin);
    check(rows[0].name==gun.name && rows[0].icon==gun.icon && rows[0].library==gun.library);
    check(rows[0].id==5 && rows[0].instanceKey==gun.instanceKey && rows[0].uses==32);
    check(rows[1].hotkeySlot==2 && !rows[1].instanceKey && rows[1].uses==3);
    // Resave while both sources are unavailable. Runtime FormIDs must not be written.
    check(Encode(rows,next,second) && data==second);
    check(Lookup(rows,3,0,Token(3,5))==&rows[0]);
    check(Lookup(rows,3,0,Token(3,7))==&rows[1]);
    check(!Lookup(rows,4,0,Token(3,5)));
    check(!Lookup(rows,3,gun.formID,Token(3,5)));
    Bind(rows,rows[0],1,true);
    check(rows[0].hotkeySlot==none && rows[1].hotkeySlot==2);
    Bind(rows,rows[0],2,false);
    check(rows[0].hotkeySlot==2 && rows[1].hotkeySlot==none);
    Bind(rows,rows[0],12,false);
    check(rows[0].hotkeySlot==2);
    rows.erase(rows.begin()+(Lookup(rows,3,0,Token(3,5))-rows.data()));
    check(!Lookup(rows,3,0,Token(3,5)) && rows.size()==1 && rows[0].id==7);
    check(Classify(false,true,false,0)==Status::Missing);
    check(Classify(true,true,false,0)==Status::Empty);
    check(Classify(true,true,true,12)==Status::Ready);
    check(Classify(true,false,false,0)==Status::Away);
    check(Classify(true,false,false,2)==Status::Uncertain);
    check(Classify(true,false,true,2)==Status::Ready);
    for (size_t n=0;n<data.size();++n) {
        check(!Decode(std::span(data).first(n),next,rows) && rows.size()==1 && next==10);
    }
    second.push_back(1);
    check(!Decode(second,next,rows));
    auto invalid = [&](Row bad) {
        check(Encode({gun,bad},10,second) && !Decode(second,next,rows));
    };
    auto bad=aid; bad.id=5; invalid(bad);
    bad=aid; bad.hotkeySlot=1; invalid(bad);
    bad=aid; bad.hotkeySlot=12; invalid(bad);
    bad=aid; bad.type="WEAP"; invalid(bad);
    bad=aid; bad.name.assign(65536,'x'); check(!Encode({bad},10,second));
    check(Encode({},50,second) && Decode(second,next,rows) && rows.empty() && next==50);
    for (unsigned i=0;i<500;++i) {
        auto item=gun; item.id=i+1; item.instanceKey+=i;
        item.hotkeySlot=i<12 ? i : none;
        rows.push_back(item);
    }
    check(Encode(rows,501,second) && Decode(second,next,rows) && rows.size()==500);
    check(rows[499].hotkeySlot==none && rows[11].hotkeySlot==11);
    std::cout << checks << " archive checks passed (including every truncated prefix)\n";
}
