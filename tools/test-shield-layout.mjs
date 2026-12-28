// Run the layout routines in a mocked inventory renderer. No game files needed.
import fs from "node:fs";
import assert from "node:assert/strict";
const src=fs.readFileSync(new URL("../src/as3/aozora/favorites/ShieldLayout.as",import.meta.url),"utf8");
const code=src.slice(src.indexOf("private static const"),src.lastIndexOf("    }"))
 .replace(/private static const/g,"const")
 .replace(/(?:private|public) (var|function)/g,"$1")
 .replace(/:(?:MovieClip|Array|Object|TextField|DisplayObject|Dictionary|String|Boolean|Number|Class|Error|int|uint|void)\b/g,"")
 .replace(/ as (?:Class|MovieClip|TextField|DisplayObject)\b/g,"")
 .replace(/ is Function/g," instanceof Function")
 .replace(/for each \(var child in/g,"for (var child of")
 .replaceAll("for (var v in attached)", "for (var v of attached.keys())")
 .replace(/(attached|failures)\[view\] = (\w+);/g,"$1.set(view,$2);")
 .replace("delete attached[view];","attached.delete(view);")
 .replace(/(attached|failures)\[(view|v)\]/g,"$1.get($2)");
class Clip {
  constructor(){this.alpha=1;this.children=[];this.visible=true;this.y=0;this.height=12;this.width=16;this.stage=true}
  addChild(c){this.children.push(c);c.parent=this}
  removeChild(c){assert.ok(this.children.includes(c));this.children.splice(this.children.indexOf(c),1);c.parent=null}
  getChildAt(i){return this.children[i]}
  get numChildren(){return this.children.length}
}
class Extra { constructor(mc,objAttr,isFixed=false){Object.assign(this,{mc,objAttr,isFixed})} }
const engine=new Function("MovieClip","TextField","TextFieldAutoSize","TextFormat","Dictionary","int",
  code+";return {begin,finish,show,dirty,glyph,get front(){return front;}};")(Clip,Clip,{LEFT:1},class {},class extends Map {constructor(){super()}},Number);
const rows=[{nodeID:2,formID:34,text:"[Pistol] 手枪 | Auto",favorite:0,count:1,price:99},
 {nodeID:3,formID:34,text:"[Pistol] 手枪 | Auto",favorite:1,count:1,price:44},
 {nodeID:5,formID:2,text:"[Aid] 治疗针",favorite:0,count:6,price:20}].map(Object.freeze);
const before=JSON.stringify(rows);
function row(fall) {
 const view=new Clip();view.itemIndex=0;view.selected=false;
 const fav=view.FavIcon_mc=new Clip();fav.addChild(new Clip());view.addChild(fav);fav.visible=false;
 if(fall)view.mod={extraIcons:[new Extra(fav,"favorite")]};
 view.draws=0;
 view.SetEntryText=(copy,opt)=>{
  assert.equal(opt,"text");assert.ok(!rows.includes(copy));view.draws++;
  copy.text="[AutoTag] "+copy.text;
  if(fall)for(const icon of view.mod.extraIcons)icon.mc.visible=!!copy[icon.objAttr];
  else fav.visible=copy.favorite>0;
 };
 return view;
}
function draw(v,arr,index,slot){
 v.itemIndex=index;engine.begin(arr);
 if(slot!==null)assert.ok(engine.show(v,arr,index,arr[index],slot,"text"));
 engine.finish();
}
for(let i=0;i<13;i++)assert.equal(engine.glyph(i),"1234567890-=*"[i]);
const v=row(true);v.textField=new Clip();v.addChild(v.textField);
Object.assign(v.textField,{width:155,x:30,y:2,height:22,text:"手枪",textColor:0xffffff});
draw(v,rows,0,0);draw(v,rows,0,0);assert.equal(v.draws,0);
assert.equal(engine.front,1);assert.equal(v.mod.extraIcons.length,1);assert.equal(v.children[2].children[0].text,"1");
v.selected=true;assert.ok(engine.dirty());draw(v,rows,0,0);assert.equal(v.draws,0);
v.FavIcon_mc.visible=true;
draw(v,rows,1,12);assert.equal(v.FavIcon_mc.alpha,0);assert.equal(v.children[2].children[0].text,"*");
draw(v,rows,1,null);assert.equal(v.FavIcon_mc.alpha,1);assert.ok(v.FavIcon_mc.visible);
const sorted=[...rows].sort((a,b)=>a.price-b.price);
draw(v,sorted,0,11);assert.equal(v.children[2].children[0].text,"=");
draw(v,sorted,2,2);assert.equal(v.children[2].children[0].text,"3");
engine.finish(true);assert.equal(v.numChildren,2);assert.equal(v.mod.extraIcons.length,1);
assert.deepEqual(sorted.map(r=>r.nodeID),[5,3,2]);
const vanilla=row(false);draw(vanilla,rows,0,4);assert.ok(vanilla.FavIcon_mc.visible);
assert.equal(vanilla.FavIcon_mc.alpha,1);assert.equal(vanilla.FavIcon_mc.numChildren,2);draw(vanilla,rows,0,null);
assert.equal(vanilla.FavIcon_mc.numChildren,1);assert.ok(!vanilla.FavIcon_mc.visible);
const failure=row(true);failure.SetEntryText=()=>{throw Error("renderer")};
engine.begin(rows);assert.equal(engine.show(failure,rows,0,rows[0],0,"text"),false);engine.finish();
assert.equal(failure.mod.extraIcons.length,1);assert.equal(failure.numChildren,1);
assert.equal(JSON.stringify(rows),before);
console.log("Test27 isolated row draw, FallUI icons, selection, sorting, reuse, cleanup, rollback and vanilla slot passed");


const gf=row(true); gf.textField=new Clip();gf.addChild(gf.textField);
Object.assign(gf.textField,{width:140,x:31,y:2,height:20,text:"皮革短裙",textColor:0x89ffaa});
const proxy=Object.defineProperty({...rows[0]},"nodeID",{value:2,enumerable:false}), proxyList=[proxy];
draw(gf,proxyList,0,1);
assert.equal(gf.draws,0);assert.equal(gf.numChildren,3);
const title=gf.textField;
const x=title.x;assert.ok(x>31);assert.equal(x+title.width,171);
draw(gf,proxyList,0,1);assert.equal(title.x,x);
assert.equal(title.text,"皮革短裙");
title.x=42;title.width=180;gf.selected=true;draw(gf,proxyList,0,1);
assert.equal(title.x+title.width,222);assert.equal(gf.children[2].children[0].textColor,0);
draw(gf,proxyList,0,null);assert.equal(title.x,42);assert.equal(title.width,180);
assert.equal(gf.numChildren,2);assert.equal(gf.mod.extraIcons.length,1);
console.log("Non-enumerable row fallback, title bounds, selection and restoration passed");


gf.FavIcon_mc.visible=true;gf.FavIcon_mc.alpha=.7;
gf.LegendaryIcon_mc=new Clip();gf.SearchIcon_mc=new Clip();gf.EquipIcon_mc=new Clip();
draw(gf,proxyList,0,1);assert.equal(gf.FavIcon_mc.alpha,0);
assert.equal(gf.children[2].alpha,1);assert.equal(gf.children[2].children[0].text,"2");
for(const icon of [gf.LegendaryIcon_mc,gf.SearchIcon_mc,gf.EquipIcon_mc])assert.equal(icon.alpha,1);
draw(gf,proxyList,0,null);assert.equal(gf.FavIcon_mc.alpha,.7);
draw(gf,proxyList,0,12);gf.FavIcon_mc.alpha=1;assert.ok(engine.dirty());
draw(gf,proxyList,0,12);assert.equal(gf.FavIcon_mc.alpha,0);
gf.FavIcon_mc.visible=false;draw(gf,rows,2,null);
assert.equal(gf.FavIcon_mc.alpha,1);assert.equal(gf.FavIcon_mc.visible,false);
gf.FavIcon_mc.visible=true;draw(gf,proxyList,0,1);engine.finish(true);
assert.equal(gf.FavIcon_mc.alpha,1);
assert.equal(JSON.stringify(rows),before);
console.log("Test27 heart masking, focus redraw, slot protection, row reuse and cleanup passed");

const classic=row(false);
function part(name,x){
 const c=new Clip();c.x=x;classic[name]=c;classic.addChild(c);return c;
}
const field=part("textField",26),star=part("LegendaryIcon_mc",141),search=part("SearchIcon_mc",159),equip=part("EquipIcon_mc",14);
Object.assign(field,{text:"Grilled Radstag (30)",width:400,height:40,textWidth:100,textColor:0xffffff,defaultTextFormat:{size:28}});
draw(classic,rows,0,1);assert.equal(engine.front,1);
assert.equal(classic.draws,0);assert.equal(field.x+field.width,426);
assert.equal(star.x,field.x+115);assert.equal(search.x,star.x+18);assert.equal(equip.x,14);
const leading=classic.children.at(-1);assert.equal(leading.children[0].text,"2");
assert.ok(leading.x<field.x);assert.equal(field.text,"Grilled Radstag (30)");
classic.selected=true;draw(classic,rows,0,1);assert.equal(leading.children[0].textColor,0);
draw(classic,rows,0,null);assert.equal(field.x,26);assert.equal(field.width,400);assert.equal(star.x,141);assert.equal(search.x,159);
field.textWidth=395;draw(classic,rows,0,1);assert.equal(engine.front,1);
assert.ok(field.x>26);assert.equal(field.x+field.width,426);
draw(classic,rows,0,null);
field.textWidth=100;
engine.begin(rows);assert.ok(engine.show(classic,rows,0,rows[0],1,"text",true));engine.finish();
assert.equal(engine.front,1);engine.finish(true);
field.width=28;draw(classic,rows,0,1);assert.equal(engine.front,0);assert.ok(classic.FavIcon_mc.visible);
field.width=400;draw(classic,rows,0,1);assert.equal(engine.front,1);
engine.finish(true);assert.equal(field.x,26);
assert.equal(JSON.stringify(rows),before);
console.log("Test27 leading shields for both UIs, long names, trailing icons, emergency native slot and recovery passed");

const narrow=row(true);
narrow.textField=new Clip();narrow.addChild(narrow.textField);
Object.assign(narrow.textField,{width:24,x:20,height:20,text:"无副本",textColor:0xffffff});
draw(narrow,proxyList,0,1);
assert.equal(engine.front,0);assert.equal(narrow.draws,0);
assert.ok(narrow.FavIcon_mc.visible);assert.equal(narrow.FavIcon_mc.numChildren,2);
assert.equal(narrow.FavIcon_mc.getChildAt(1).getChildAt(0).text,"2");
draw(narrow,proxyList,0,null);
assert.equal(narrow.FavIcon_mc.numChildren,1);assert.ok(!narrow.FavIcon_mc.visible);
assert.ok(narrow.FavIcon_mc.children[0].visible);
console.log("Non-enumerable FallUI emergency anchor and cleanup passed");
