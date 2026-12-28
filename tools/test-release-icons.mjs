import fs from "node:fs";
import assert from "node:assert/strict";
const src=fs.readFileSync("src/as3/aozora/favorites/SkyuiLikeMenuPanel.as","utf8");
const code=src.slice(src.indexOf("var icon:Sprite = new Sprite();",src.indexOf("private function createRow(")),src.indexOf('icon.name = "itemIcon"')).replaceAll(":Sprite","");
const choose=new Function("item","iconMode","available",`
class Sprite { addChild(c){this.art=c} }
let type="WEAP",rawName="Gun",iconCategory="Pistol",requested=false;
const FallbackIconFactory={create:()=>"basic"};
function drawFusion(icon,runs){if(runs!=="ready")return false;icon.art="fusion";return true}
function makeFallUIIcon(name,type,path,cls){requested=true;return available?path+"/"+cls:null}
${code}
return [icon.art,requested];`);
const tag={iconClass:"Pistol",iconLibrary:"Library"};
assert.deepEqual(choose({...tag,fusionRuns:"ready"},2,true),["fusion",false]);
assert.deepEqual(choose(tag,2,true),["Library/Pistol",true]);
assert.deepEqual(choose(tag,0,true),["Library/Pistol",true]);
assert.deepEqual(choose(tag,1,true),["basic",false]);
assert.deepEqual(choose(tag,2,false),["basic",true]);
assert.deepEqual(choose({},2,false),["basic",false]);
console.log("6 sidebar icon selection cases passed");
