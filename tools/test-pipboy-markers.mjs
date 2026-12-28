import fs from "node:fs";
import assert from "node:assert/strict";
const src=fs.readFileSync(new URL("../src/as3/aozora/favorites/AozoraPipboyMarks.as",import.meta.url),"utf8");
function part(start,end){
 const i=src.indexOf(start), j=src.indexOf(end,i);
 assert.ok(i>=0&&j>i);
 return src.slice(i,j)
 .replace(/private function/g,"function")
 .replace(/:(?:DisplayObjectContainer|TextFormat|TextField|TextLineMetrics|MovieClip|Point|Object|String|Array|uint|Boolean|int|void)\b/g,"")
 .replace(/ as (?:TextField|Object)\b/g,"")
 .replace(/for each \(var (\w+) in (\w+)\)/g,"for (var $1 of $2)")
 .replace("delete decorated[field];","decorated.delete(field);")
 .replace("decorated[field] = state;","decorated.set(field,state);")
 .replaceAll("decorated[field]","decorated.get(field)")
 .replace("seen[field] = true;","seen.add(field);");
}
const make=new Function("uint","Point","layout","addChild",`
let ready=true,fallList=false,pageScan=false,owner=null,sample="",links=0;

const int=v=>v|0,TextFieldType={INPUT:"input"},globalToLocal=p=>p,decorated=new Map();
let matched,embedded,fields,overlays,lookup,nodes,seen,hit,pending,entries;
${part('private function restore','private function clearAll')}
${part('private function selectedMarker','private function refresh')}
${part('private function displayName','            ++matched;')}
 ++matched;
}
return function render(rows,labels,jobs=[],list=null){
 owner=list;
 matched=embedded=fields=overlays=0;
 seen=new Set(); hit={};pending=jobs.slice();entries=jobs.map(j=>j.entry);
 if(true){
 ${part("lookup = {};","var page:Object")}
 for(const [field,entry,primary=false] of labels) consider(field,entry,0,primary);
 drawPending();
 for(const f of decorated.keys()) if(!seen.has(f))restore(f);
 render.repaint=()=>{for(const [field,state] of decorated)positionBadge(field,state)};
 render.repaint();
 return {matched,overlays};
}`);
let draws=0,created=0;
const layer=new Set();
const names={globalToLocal:p=>p,addChild(c){if(c.parent)c.parent.removeChild(c);c.parent=this;layer.add(c)},removeChild(c){layer.delete(c);c.parent=null}};
const run=make(v=>v>>>0,class {constructor(x,y){Object.assign(this,{x,y})}},{
 shield(slot){created++;const tf={defaultTextFormat:{},setTextFormat(fmt){this.textColor=fmt.color},text:"1234567890-="[slot]||"*"};return {transform:{},width:20,getChildAt:()=>tf}},
 show(){draws++;return true}
},c=>{c.parent={removeChild:x=>layer.delete(x)};layer.add(c)});
const name="Scoped .44 Pistol";
const a={form:846205,node:10,qty:2,label:name,slot:1,unique:true};
const b={...a,node:11,qty:1,slot:4294967295};
const row=x=>({nodeID:x.node,count:x.qty,text:name,formID:x.form});
function field(text,y=0){return {parent:names,text,height:32,textColor:123,getTextFormat(){return {color:this.glyphColor??this.textColor}},getLineMetrics(){return {x:2,width:100,height:28}},localToGlobal(p){p.y+=y;return p}}}
const f=field(name+" (2)");
function show(entry,expected,rows=[a,b],primary=false){
 const before=f.text;
 run(rows,[[f,entry,primary]]);
 assert.equal(f.text,before);
 assert.equal(layer.size,expected?1:0);
 assert.equal([...layer][0]?.getChildAt(0).text,expected);
}
show(row(a),"2");
f.textColor=0;show(row(a),"2");assert.equal([...layer][0].getChildAt(0).textColor,0);
for(const [slot,k] of [..."1234567890-=*"].entries())show(row(a),k,[{...a,slot}]);
show(row(a),undefined,[]);show(null,"2");
f.text=name;show(row(b),"*");show(row(a),"2");
show({...row(a),nodeID:22},undefined);show({...row(b),formID:9},undefined);
show(null,undefined,[{...b,unique:false}]);
f.text="1 New weapon";show(null,undefined);
const tagged={...b,label:"[Pistol] M9A3 | Silenced"};
f.text="M9A3";show(row(b),"*",[tagged],true);
show({...row(b),nodeID:92},undefined,[tagged],true);
show({...row(b),count:3},undefined,[tagged],true);
f.text="M9A3 | Silenced";show(row(b),"*",[tagged]);
f.text="[Pistol] "+name;show(row(b),"*");
f.text="12";show(row(b),undefined,[tagged]);
console.log("Identity, quantity, tags, selection, slots and recycled labels passed");
const items=Array.from({length:5},(_,i)=>({...b,node:i+1,form:i+10,label:"Gun "+i,slot:i}));
const jobs=items.map((linked,index)=>({linked,index,entry:row(linked),view:{textField:{visible:false}}}));
const labels=items.map((item,i)=>[Object.freeze(field(item.label,i*40)),null]);
created=0;
for(let t=0;t<180;t++){
 const r=run(items,labels,jobs.reverse());
 assert.deepEqual(r,{matched:5,overlays:5});assert.equal(layer.size,5);
}
assert.equal(created,5);assert.equal(draws,0);
assert.deepEqual([...layer].map(c=>c.y),[16,56,96,136,176]);
run(items,labels.slice(1),jobs);assert.equal(layer.size,4);assert.equal(draws,0);
run(items,[],[]);assert.equal(layer.size,0);
run(items,[],jobs);assert.equal(draws,5);
console.log("Mixed Fusion list: 180 frames, 5 badges, no duplicate slots or text writes, cleanup passed");

const list={selectedEntry:jobs[0].entry,selectedIndex:4};
run(items,labels,jobs,list);
const colors=()=>[...layer].map(c=>c.getChildAt(0).textColor);
assert.deepEqual(colors(),[0,123,123,123,123]);
list.selectedEntry=jobs[2].entry;
run.repaint();
assert.deepEqual(colors(),[123,123,0,123,123]);
list.selectedEntry={...jobs[2].entry,nodeID:90};
run.repaint();
assert.deepEqual(colors(),[123,123,123,123,123]);
delete list.selectedEntry;
run.repaint();
assert.deepEqual(colors(),[123,123,123,123,0]);
list.selectedIndex=-1;
run.repaint();
assert.deepEqual(colors(),[123,123,123,123,123]);
run(items,labels,jobs.slice().reverse(),{selectedIndex:0});
assert.deepEqual(colors(),[123,123,123,123,0]);
assert.equal(draws,5);
console.log("Fusion selection inversion, late focus change, node identity, clearing and reordered index passed");


const inkLabel=field(items[0].label);
const stock={...jobs[0],view:{selected:true,textField:{visible:false}}};
run(items,[[inkLabel,null]],[stock],{selectedIndex:-1});
assert.deepEqual(colors(),[0]);
const badge=[...layer][0];
assert.equal(badge.parent, names);
assert.equal(badge.transform.colorTransform,undefined);
assert.equal(badge.getChildAt(0).defaultTextFormat.color,0);
assert.equal(badge.name,"aozoraFusionBadge32");
stock.view.selected=false;run.repaint();assert.deepEqual(colors(),[123]);
inkLabel.glyphColor=0;run.repaint();assert.deepEqual(colors(),[0]);
inkLabel.glyphColor=0xffffff;run.repaint();assert.deepEqual(colors(),[0xffffff]);
inkLabel.parent={...names};
run.repaint();assert.equal(badge.parent,inkLabel.parent);
assert.equal(layer.size,1);
inkLabel.parent.removeChild(badge);
run.repaint();assert.equal(layer.size,1);
run([],[],[]);assert.equal(layer.size,0);
console.log("Fusion text layer, no RGB offset, focus, glyph format, remount and cleanup passed");
