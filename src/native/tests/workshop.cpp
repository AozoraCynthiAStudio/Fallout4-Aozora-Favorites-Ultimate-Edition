#include "Aozora/Workshop.h"
#include <iostream>
#include <fstream>
#include <regex>
#include <string>
#include <stdexcept>
using namespace Aozora::SWF::Workshop;
int checks = 0;
void check(bool ok) {
    if (!ok) { std::cerr << "failed check " << checks+1 << std::endl; std::exit(1); }
    ++checks;
}

// Replay probe samples. A token is only meaningful inside one session and world.
// Use the complete logged mods and name as an opaque signature, not as proof of identity.
void replay(const char* path) {
    std::ifstream input(path);
    std::string line;
    const std::regex weap(R"(^WEAP form=(\w+) stackToken=(\w+) extraToken=(\w+) .* count=(\d+) .* mods=(.*)$)");
    std::smatch m;
    std::vector<Row> before, after;
    int phase = 0;
    while (std::getline(input,line)) {
        if (line.starts_with("TEST8 ")) {
            if (line.ends_with("reason=ExamineMenu.open")) {
                before.clear(); after.clear(); phase = 1;
            } else if (phase == 1 && line.ends_with("reason=ExamineMenu.close")) phase = 2;
            else if (phase == 2) break;
            else if (line.find("reason=loaded") != std::string::npos || line.find(" READY ") != std::string::npos) phase = 0;
        }
        if (phase && std::regex_match(line,m,weap)) {
            (phase == 1 ? before : after).push_back({
                static_cast<std::uint32_t>(std::stoul(m[1].str(),nullptr,16)),
                std::hash<std::string>{}(m[5].str()), std::stoull(m[2].str(),nullptr,16),
                std::stoull(m[3].str(),nullptr,16), std::stoi(m[4].str())});
        }
    }
    bool single = false, group = false;
    for (const auto& old : before) {
        const auto next = Successor(before,after,old.form,old.key);
        for (const auto& now : after) {
            if (old.form == 0x4822 && old.form == now.form && now.key != old.key && next == now.key) single = true;
            if (old.form == 0xce97d && old.count == 3 && old.form == now.form &&
                old.key == now.key && now.count == 1 && !next) group = true;
        }
    }
    check(single); check(group);
    std::cout << "Probe A: 10mm rebound; .44 original signature retained\n";
}
int main(int argc,char** argv) {
    const Row a{1,11,101,201,1}, b{1,12,101,201,1}, group{1,11,101,201,3};
    const Row other{1,22,102,202,1};
    check(Successor({a},{b},1,11)==12);
    check(Successor({a,other},{other,b},1,11)==12);
    check(!Successor({a},{a},1,11)); check(!Successor({a},{},1,11));
    check(!Successor({a},{other},1,11));
    check(!Successor({a},{Row{1,12,101,333,1}},1,11));
    check(!Successor({a},{Row{1,12,301,201,1}},1,11));
    check(!Successor({group},{a,other},1,11));
    check(!Successor({group},{b},1,11));
    check(!Successor({a},{Row{1,12,101,201,2}},1,11));
    check(!Successor({a,b},{b},1,11));
    check(!Successor({a},{b,Row{1,12,302,304,1}},1,11));
    check(!Successor({a,a},{b},1,11));
    check(!Successor({a},{Row{2,12,101,201,1}},1,11));
    check(!Successor({Row{1,11,101,0,1}},{b},1,11));
    const Row two{1,11,101,201,2}, child{1,12,102,202,1}, sibling{1,33,103,203,1};
    // Splitting 3->2+1 or 2->1+1 must never transfer the parent's binding.
    check(!Successor({group},{child,two},1,11));
    check(!Successor({two},{a,child},1,11));
    check(!Successor({group,sibling},{sibling,two,child},1,11));
    check(!Successor({group},{b,Row{1,11,104,204,2}},1,11));
    // Multiple backing stacks, including a changed singleton with the same address.
    const Row copy{1,11,104,204,1};
    check(!Successor({a,copy},{b,copy},1,11));
    check(!Successor({a,Row{1,11,104,204,2}},{b,Row{1,11,104,204,2}},1,11));
    check(!Successor({copy,two},{copy,a,child},1,11));
    // Once explicitly favorited, a separate singleton can still follow another edit.
    const Row edited{1,44,102,202,1};
    check(Successor({child,two},{two,edited},1,12)==44);
    check(!Successor({child,two},{two,edited},1,11));
    check(!Successor({child,two},{two,other},1,11));
    check(!Successor({a,other},{Row{1,22,101,201,1},other},1,11));
    check(!Successor({a},{b,copy},1,11));
    if (argc==2) replay(argv[1]);
    std::cout << checks << " checks passed\n";
}
