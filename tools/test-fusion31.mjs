import fs from "node:fs";
import assert from "node:assert/strict";
import {execFileSync} from "node:child_process";
import path from "node:path";
import {fileURLToPath} from "node:url";
process.chdir(fileURLToPath(new URL("../", import.meta.url)));
// Run the production packet encoder with a synthetic Framework Lookup.
// Neither the game nor any third-party DLL is loaded here.
fs.mkdirSync("build",{recursive:true});
fs.writeFileSync("build/packet31.cpp",`
#include "../src/native/include/Aozora/FusionContours.h"
#include <cassert>
#include <iostream>
#include <vector>
#include <random>
using namespace Aozora::SWF::Fusion;
int main(){
 std::vector<Run> runs={{63,0,2,255}};
 assert(Contours(runs).empty());
 runs={{0,0,64,255},{0,1,64,255},{63,63,1,32},{3,4,6,127}};
 std::cout<<Contours(runs);
 std::mt19937 rng(31);
 for(int i=0;i<80;++i){
  runs.clear();
  for(int j=0;j<4096;++j) if(rng()%3==0)runs.push_back({j%64,j/64,1,int(rng()%255+1)});
  assert(!Contours(runs).empty());
 }
}`);
fs.writeFileSync("build/packet31.cmd",String.raw`@echo off
rem Run in an x64 Native Tools Command Prompt with cl.exe on PATH.
cl /nologo /MD /std:c++20 /EHsc build\packet31.cpp /Fo:build\packet31.obj /Fe:build\packet31.exe || exit /b 1
`);
execFileSync("cmd.exe",["/c","build\\packet31.cmd"]);
const packet=execFileSync(path.resolve("build/packet31.exe"),{encoding:'ascii'});
const src=fs.readFileSync("src/as3/aozora/favorites/SkyuiLikeMenuPanel.as","utf8");
const code=src.slice(src.indexOf("public function ApplyFusionIcon"),src.indexOf("private function makeFallUIIcon"))
.replace(/(public|private) function/g,"function").replace(/:(int|String|Boolean|void|Object|Sprite|Shape|Graphics)\b/g,"").replace(/ as Sprite/g,"");
class Shape {
 constructor(){this.fills=[];this.graphics={beginFill:(_,a)=>this.fills.push({alpha:a,paths:[]}),endFill:()=>{},moveTo:(x,y)=>this.fills.at(-1).paths.push([[x,y]]),lineTo:(x,y)=>this.fills.at(-1).paths.at(-1).push([x,y])}}
}
const holder={children:["fallback"],get numChildren(){return this.children.length},removeChildAt(){this.children.shift()},addChild(x){this.children.push(x)}};
const items=[{}, {}, {}],visible=[items[2],items[0]];
const rowLayer={getChildByName(k){assert.equal(k,"favoriteRow_0");return {getChildByName(n){assert.equal(n,"itemIcon");return holder}}}};
const {drawFusion,ApplyFusionIcon}=new Function("Shape","items","visibleItems","rowLayer",code+";return {drawFusion,ApplyFusionIcon}")(Shape,items,visible,rowLayer);
ApplyFusionIcon(1,packet);
assert.equal(items[1].fusionRuns,packet);
assert.equal(holder.children[0],"fallback");
assert.equal(drawFusion(holder,"invalid"),false);
assert.equal(drawFusion(holder,"~~~~~"),false);
assert.equal(holder.children[0],"fallback");
ApplyFusionIcon(2,packet);
assert.equal(holder.numChildren,1);
const fills=holder.children[0].fills;
assert.deepEqual(fills.map(v=>v.alpha),[1/8,3/7,1]);
assert.deepEqual(fills.map(v=>v.paths.length),[3,2,1]);
assert.deepEqual(fills[2].paths[0],[[0,0],[64,0],[64,2],[0,2],[0,0]]);
assert.equal(items[0].fusionRuns,undefined);
assert.equal(holder.children[0].scaleX*64,22);
assert.ok(!src.includes("loadIconLibrary();") && src.includes("iconMode != 1 && item && item.iconClass"));
console.log("Test31 contour merging, 80 random grids, opacity, filtered and deferred rows passed");
