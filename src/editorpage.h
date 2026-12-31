// Layout editor served at http://<glance-ip>/editor (and at 192.168.8.1/editor on the setup hotspot).
// Plain HTML and JavaScript, no outside files, so it works on the setup hotspot with no internet.
#pragma once
#include <pgmspace.h>

static const char EDITOR_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sentinel Glance layout</title>
<style>
:root{--bg:#f2f4f7;--card:#fff;--ink:#1d2433;--mute:#667085;--line:#d0d5dd;--acc:#2f6fed;--red:#d93025;--ok:#1e9e57}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.4 -apple-system,system-ui,sans-serif}
main{max-width:900px;margin:0 auto;padding:14px}h1{font-size:20px;margin:4px 0 4px}h2{font-size:15px;margin:0 0 8px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px;margin-bottom:12px}
label{display:block;font-size:12px;color:var(--mute);margin:8px 0 3px}
input,select{width:100%;padding:7px;border:1px solid var(--line);border-radius:6px;font:inherit;background:#fff}
input[type=color]{padding:2px;height:34px}
.g2{display:grid;grid-template-columns:1fr 1fr;gap:10px}.g3{display:grid;grid-template-columns:1fr 1fr 1fr;gap:10px}.g4{display:grid;grid-template-columns:repeat(4,1fr);gap:8px}
@media(max-width:560px){.g3{grid-template-columns:1fr 1fr}}
button{padding:8px 14px;border:0;border-radius:6px;background:var(--acc);color:#fff;font:inherit;font-weight:600;cursor:pointer}
button.ghost{background:#fff;color:var(--acc);border:1px solid var(--acc)}button.danger{background:#fff;color:var(--red);border:1px solid var(--red)}
button.small{padding:4px 9px;font-size:13px}button:disabled{opacity:.5}
.tabs{display:flex;gap:6px;flex-wrap:wrap;margin:10px 0}.tabs button{background:#fff;color:var(--ink);border:1px solid var(--line)}.tabs button.on{background:var(--acc);color:#fff;border-color:var(--acc)}
.bar{display:flex;gap:10px;align-items:center;position:sticky;bottom:0;background:var(--bg);padding:10px 0;flex-wrap:wrap}
#msg{font-size:13px;color:var(--mute)}#msg.err{color:var(--red)}.mute{color:var(--mute);font-size:13px}.hide{display:none}
.chips{display:flex;gap:6px;flex-wrap:wrap;margin:6px 0}
.chip{padding:5px 10px;border:1px solid var(--line);border-radius:16px;background:#fff;cursor:pointer;font-size:13px}.chip.on{background:var(--acc);color:#fff;border-color:var(--acc)}
#grid{position:relative;background:#e4e8ee;border:1px solid var(--line);border-radius:8px;touch-action:none;margin:8px 0;user-select:none}
.cell{position:absolute;border:1px dashed #c3cad6;cursor:pointer}
.w{position:absolute;border-radius:6px;background:#fff;border:2px solid var(--acc);overflow:hidden;font-size:12px;padding:3px 5px;cursor:grab;display:flex;flex-direction:column;justify-content:center}
.w.sel{outline:3px solid #ffb020}.w b{font-size:13px}.w .v{color:var(--mute)}
table{width:100%;border-collapse:collapse}td,th{padding:6px 4px;border-top:1px solid var(--line);text-align:left;font-size:14px;vertical-align:top}th{font-size:12px;color:var(--mute);border:0}
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
</style></head><body><main>
<h1>Sentinel Glance layout</h1>
<div class="mute" id="state">Loading...</div>
<div class="tabs" id="tabs"></div>

<div id="t_screens">
<section>
<div class="row"><b>Screens</b><span class="chips" id="scrChips" style="margin:0"></span><button class="ghost small" id="addScr">Add screen</button></div>
<div class="g3">
<div><label>Screen title</label><input id="scrTitle" maxlength="15"></div>
<div><label>Display</label><select id="prof"></select></div>
<div><label>&nbsp;</label><button class="danger small" id="delScr">Delete this screen</button></div>
</div>
<div class="row" style="margin-top:8px"><span class="mute">Add a tile:</span><span id="adders" class="chips" style="margin:0"></span></div>
<div id="grid"></div>
<div class="mute">Tap an empty cell to put the chosen tile there. Drag a tile to move it. The tile you select shows its settings below.</div>
<div class="row" style="margin-top:6px"><button class="ghost small" id="copyCore">Copy tiles from Core2 to this display</button></div>
</section>
<section id="props" class="hide"><h2>Selected tile</h2>
<div class="g3">
<div><label>Kind</label><select id="pType"></select></div>
<div id="pSrcBox"><label>Value</label><select id="pSrc"></select></div>
<div id="pSrc2Box"><label id="pSrc2Lbl">Second value (right-hand scale, optional)</label><select id="pSrc2"></select></div>
<div id="pSrc3Box"><label>Third ring (inner, optional)</label><select id="pSrc3"></select></div>
<div id="pTextBox"><label>Text</label><input id="pText" maxlength="15"></div>
</div>
<div class="g4">
<div><label>Column</label><input id="pX" type="number" min="0"></div><div><label>Row</label><input id="pY" type="number" min="0"></div>
<div><label>Width (cells)</label><input id="pW" type="number" min="1"></div><div><label>Height (cells)</label><input id="pH" type="number" min="1"></div>
</div>
<div class="row"><div style="width:120px"><label>Colour</label><input id="pColor" type="color" value="#2f6fed"></div><button class="ghost small" id="pNoColor" style="margin-top:20px">Default colour</button><button class="danger small" id="pDel" style="margin-top:20px">Remove tile</button></div>
</section>
</div>

<div id="t_sources" class="hide">
<section><h2>Values</h2>
<div class="mute">A value is one reading from a controller or doser. Tiles show values. Quick add:</div>
<div class="chips" id="quick"></div>
<table><thead><tr><th>Name</th><th>Where</th><th>Now</th><th></th></tr></thead><tbody id="srcRows"></tbody></table>
</section>
<section id="srcEd" class="hide"><h2>Edit value</h2>
<div class="g3">
<div><label>Name on the tile</label><input id="sLabel" maxlength="15"></div>
<div><label>Controller</label><select id="sDev"></select></div>
<div><label>Kind</label><select id="sKind"><option value="reg">Controller register</option><option value="pump">Doser pump</option><option value="api">GHL API value (ProfiLux 4, Mitras)</option><option value="apex">Neptune Apex</option><option value="aquarino">Aquarino KH</option></select></div>
</div>
<div class="g3">
<div id="sPathBox"><label id="sPathLbl">GHL API value</label><input id="sPath" list="apiPaths" maxlength="40"><datalist id="apexPaths"></datalist><datalist id="aqPaths"><option value="home:VAL.Alkalinity.VL"><option value="ph:VL"><option value="target:VL"><option value="auto:PRG.pct"></datalist><button type="button" id="sBrowse" class="ghost small hide">Browse this Apex</button><datalist id="apiPaths"><option value="SENSOR[0] ACTVALUE"><option value="SENSOR[1] ACTVALUE"><option value="SENSOR[2] ACTVALUE"><option value="SWITCHCHANNEL[0] ACTCURRENT"><option value="DOSER[0] FILLLEVEL"><option value="FLOWSENSOR[0] ACTFLOW"><option value="KHDIRECTOR ACTVALUE"><option value="IONDIRECTOR[0] ACTVALUE"></datalist></div>
<div id="sRegBox"><label>Register</label><input id="sReg" type="number" min="0" max="65535"></div>
<div id="sPumpBox"><label>Pump 1 to 6</label><input id="sPump" type="number" min="1" max="6"></div>
<div id="sCapBox"><label>Container size (mL)</label><input id="sCap" type="number" min="0"></div>
<div><label>Divide raw value by</label><input id="sScale" type="number" step="any" min="0"></div>
<div><label>Decimals</label><input id="sDec" type="number" min="0" max="3"></div>
<div><label>Unit</label><input id="sUnit" maxlength="7"></div>
</div>
<div class="g3">
<div><label>Low limit (blank = none)</label><input id="sLow" type="number" step="any"></div>
<div><label>High limit (blank = none)</label><input id="sHigh" type="number" step="any"></div>
<div id="sMaskBox"><label>Controller alarm sensor (0 = none)</label><input id="sMask" type="number" min="0" max="32"></div>
</div>
<div class="g3">
<div><label>Target (blank = none)</label><input id="sTarget" type="number" step="any"></div>
<div><label>Ring range, +/- (blank = auto)</label><input id="sSpan" type="number" step="any" min="0"></div>
</div>
<p class="mute" id="sNote"></p>
<div class="row"><button class="small" id="sDone">Done</button><button class="danger small" id="sDel">Remove value</button></div>
</section>
</div>

<div id="t_devices" class="hide"><section><h2>Controllers</h2>
<div class="mute">Tiles refer to a controller by its number. Add or change controllers on the <a href="/">setup page</a>.</div>
<table><thead><tr><th>#</th><th>Name</th><th>Address</th><th>Type</th></tr></thead><tbody id="devRows"></tbody></table></section></div>

<div id="t_display" class="hide"><section><h2>Display</h2>
<label>Change screens every (seconds, 0 = stay on the first)</label><input id="rot" type="number" min="0" max="120" style="max-width:160px">
<p class="mute">With more than one screen the Glance moves to the next one on this timer. A touch pauses it for a minute, and tapping the screen shows the next one.</p>
<table><thead><tr><th>Display</th><th>Grid</th></tr></thead><tbody id="profRows"></tbody></table></section></div>

<div id="t_system" class="hide"><section><h2>Save, share, start over</h2>
<div class="row"><button class="ghost" id="exp">Download layout file</button><button class="ghost" id="imp">Load layout file</button><input id="impFile" type="file" accept=".json,application/json" class="hide"></div>
<p class="mute">Loading a file only fills in this page. Press Save to put it on the Glance.</p>
<div class="row"><button class="danger" id="reset">Go back to the original home screen</button></div>
<p class="mute">This removes the saved layout. The Glance shows its original home screen again, with the graph and the doser page.</p></section></div>

<div class="bar"><button id="save">Save to Glance</button><button class="ghost" id="reload">Discard changes</button><span id="msg"></span></div>
</main>
<script>
"use strict";
const $=id=>document.getElementById(id);
const PROFS=[{k:"core2",n:"Core2 and 3.5 inch E32R35T",c:8,r:6},{k:"aitrip28",n:"AITRIP 2.8 inch (240 x 320)",c:6,r:8},{k:"crowpanel42",n:"CrowPanel 4.2 inch e-paper (400 x 300)",c:10,r:7}];
const TYPES={number:"Number",dot:"Status dot",bar:"Bar",spark:"Graph",rings:"Rings",alarms:"Alarm summary",clock:"Clock",text:"Text"};
const NEEDSRC={number:1,dot:1,bar:1,spark:1,rings:1};
const QUICK=[
 {t:"pH",label:"pH",kind:"reg",reg:10000,scale:100,decimals:2,unit:""},
 {t:"Temperature F",label:"Temp",kind:"reg",reg:10013,scale:10,decimals:1,unit:"F"},
 {t:"Temperature C",label:"Temp",kind:"reg",reg:10008,scale:10,decimals:1,unit:"C"},
 {t:"Wi-Fi signal",label:"Signal",kind:"reg",reg:10628,scale:1,decimals:0,unit:"dBm"},
 {t:"GHL API sensor 1 (ProfiLux 4)",label:"Sensor 1",kind:"api",path:"SENSOR[0] ACTVALUE",scale:1,decimals:1,unit:""},
 {t:"Apex temperature",label:"Temp",kind:"apex",path:"input:Temp",scale:1,decimals:1,unit:"F"},
 {t:"Apex outlet on/off",label:"Outlet",kind:"apex",path:"output:1_1",scale:1,decimals:0,unit:""},
 {t:"Aquarino KH",label:"KH",kind:"aquarino",path:"home:VAL.Alkalinity.VL",scale:1,decimals:2,unit:"dKH"},
 {t:"Aquarino pH",label:"KH pH",kind:"aquarino",path:"ph:VL",scale:1,decimals:2,unit:""},
 {t:"Doser pump",label:"Pump 1",kind:"pump",pump:1,capacityML:5000,scale:50,decimals:0,unit:"%"}];
let L=null,devs=[],live={},tab="screens",si=0,pi=0,sel=-1,sSel=-1,addType="number",dirty=false;
function msg(t,e){const m=$("msg");m.textContent=t||"";m.className=e?"err":""}
function mark(){dirty=true;msg("Not saved yet")}
function blank(){return{version:2,sources:[],screens:[{id:"home",title:"Home",profiles:{core2:[],aitrip28:[],crowpanel42:[]}}],rotateSec:10}}
function ws(){const s=L.screens[si];return s.profiles[PROFS[pi].k]||(s.profiles[PROFS[pi].k]=[])}
function thr(id){return (L.thresholds&&L.thresholds[id])||{}}
function devName(id){const i=parseInt(String(id).slice(1),10)-1;const d=devs[i];return d&&d.name?d.name:id}
async function load(){
 msg("");
 try{
  const [r,c]=await Promise.all([fetch("/api/layout"),fetch("/api/config")]);
  const act=r.headers.get("X-Layout-Active")==="1";L=await r.json();const cfg=await c.json();devs=cfg.devices||[];
  $("state").textContent=act?"A custom layout is on the Glance now.":"The Glance is showing its original home screen. Saving here replaces it with this layout (you can go back from the System tab).";
 }catch(e){L=blank();$("state").textContent="Could not reach the Glance. Showing an empty layout."}
 if(!L.screens||!L.screens.length)L.screens=blank().screens;
 si=0;sel=-1;sSel=-1;dirty=false;draw();pollLive();
}
async function pollLive(){try{const r=await fetch("/api/layout/live");const j=await r.json();live={};(j.sources||[]).forEach(s=>live[s.id]=s)}catch(e){}if(tab==="sources")drawSources()}
function setTab(t){tab=t;["screens","sources","devices","display","system"].forEach(k=>$("t_"+k).classList.toggle("hide",k!==t));draw()}
function drawTabs(){const T={screens:"Screens",sources:"Values",devices:"Controllers",display:"Display",system:"System"};$("tabs").innerHTML="";
 for(const k in T){const b=document.createElement("button");b.textContent=T[k];b.className=k===tab?"on":"";b.onclick=()=>setTab(k);$("tabs").appendChild(b)}}
function draw(){drawTabs();drawScreens();drawSources();drawDevices();drawDisplay()}

/* ---- screens ---- */
function drawScreens(){
 const sc=$("scrChips");sc.innerHTML="";
 L.screens.forEach((s,i)=>{const c=document.createElement("span");c.className="chip"+(i===si?" on":"");c.textContent=s.title||s.id;c.onclick=()=>{si=i;sel=-1;draw()};sc.appendChild(c)});
 $("scrTitle").value=L.screens[si].title||"";
 const p=$("prof");p.innerHTML="";PROFS.forEach((q,i)=>p.add(new Option(q.n,i)));p.value=pi;
 const a=$("adders");a.innerHTML="";for(const k in TYPES){const c=document.createElement("span");c.className="chip"+(k===addType?" on":"");c.textContent=TYPES[k];c.onclick=()=>{addType=k;drawScreens()};a.appendChild(c)}
 drawGrid();drawProps();
}
const CELL=44;
function drawGrid(){
 const g=$("grid"),P=PROFS[pi];g.style.width=P.c*CELL+"px";g.style.height=P.r*CELL+"px";g.innerHTML="";
 for(let y=0;y<P.r;y++)for(let x=0;x<P.c;x++){const c=document.createElement("div");c.className="cell";c.style.cssText=`left:${x*CELL}px;top:${y*CELL}px;width:${CELL}px;height:${CELL}px`;c.onclick=()=>addAt(x,y);g.appendChild(c)}
 ws().forEach((w,i)=>{
  const d=document.createElement("div");d.className="w"+(i===sel?" sel":"");
  d.style.cssText=`left:${w.x*CELL+1}px;top:${w.y*CELL+1}px;width:${w.cw*CELL-2}px;height:${w.ch*CELL-2}px;border-color:${w.color||"#2f6fed"}`;
  const s=w.src?L.sources.find(q=>q.id===w.src):null;
  const s2=w.src2?L.sources.find(q=>q.id===w.src2):null,s3=w.src3?L.sources.find(q=>q.id===w.src3):null;d.innerHTML=`<b>${TYPES[w.w]||w.w}</b><span class="v">${esc(s?s.label+(s2?" + "+s2.label:"")+(s3?" + "+s3.label:""):(w.w==="text"?w.text:""))}</span>`;
  d.onpointerdown=e=>startDrag(e,i,d);
  g.appendChild(d)});
}
function esc(s){return String(s==null?"":s).replace(/[&<>"]/g,c=>({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c]))}
function free(x,y,w,h,skip){const P=PROFS[pi];if(x<0||y<0||x+w>P.c||y+h>P.r)return false;return !ws().some((o,i)=>i!==skip&&x<o.x+o.cw&&o.x<x+w&&y<o.y+o.ch&&o.y<y+h)}
function addAt(x,y){
 if(ws().length>=12){msg("A screen holds up to 12 tiles",1);return}
 if(NEEDSRC[addType]&&!L.sources.length){msg("Add a value first (Values tab)",1);setTab("sources");return}
 const sizes=[[2,2],[2,1],[1,1]];let ok=null;
 for(const z of sizes)if(free(x,y,z[0],z[1],-1)){ok=z;break}
 if(!ok){msg("That spot is taken",1);return}
 const w={w:addType,x:x,y:y,cw:ok[0],ch:ok[1]};
 if(NEEDSRC[addType])w.src=L.sources[0].id;
 if(addType==="text")w.text="Text";
 ws().push(w);sel=ws().length-1;mark();drawScreens();
}
let drag=null;
function startDrag(e,i,el){
 e.preventDefault();sel=i;const w=ws()[i];drag={i:i,sx:e.clientX,sy:e.clientY,ox:w.x,oy:w.y,moved:false};
 el.setPointerCapture(e.pointerId);
 el.onpointermove=ev=>{if(!drag)return;const dx=Math.round((ev.clientX-drag.sx)/CELL),dy=Math.round((ev.clientY-drag.sy)/CELL);
  const nx=drag.ox+dx,ny=drag.oy+dy;if((dx||dy)&&free(nx,ny,w.cw,w.ch,i)){if(nx!==w.x||ny!==w.y){w.x=nx;w.y=ny;drag.moved=true;drawGrid();drawProps()}}};
 el.onpointerup=()=>{if(drag&&drag.moved)mark();drag=null;drawScreens()};
 drawScreens();
}
function drawProps(){
 const w=sel>=0?ws()[sel]:null;$("props").classList.toggle("hide",!w);if(!w)return;
 const t=$("pType");if(!t.options.length)for(const k in TYPES)t.add(new Option(TYPES[k],k));t.value=w.w;
 $("pSrcBox").classList.toggle("hide",!NEEDSRC[w.w]);$("pSrc2Box").classList.toggle("hide",w.w!=="spark"&&w.w!=="rings");$("pSrc3Box").classList.toggle("hide",w.w!=="rings");$("pSrc2Lbl").textContent=w.w==="rings"?"Second ring (middle, optional)":"Second value (right-hand scale, optional)";$("pTextBox").classList.toggle("hide",w.w!=="text");
 const s=$("pSrc");s.innerHTML="";L.sources.forEach(q=>s.add(new Option(q.label+" ("+devName(q.device)+")",q.id)));s.value=w.src||"";
 const s2=$("pSrc2");s2.innerHTML="";s2.add(new Option("None",""));L.sources.forEach(q=>s2.add(new Option(q.label+" ("+devName(q.device)+")",q.id)));s2.value=w.src2||"";
 const s3=$("pSrc3");s3.innerHTML="";s3.add(new Option("None",""));L.sources.forEach(q=>s3.add(new Option(q.label+" ("+devName(q.device)+")",q.id)));s3.value=w.src3||"";
 $("pText").value=w.text||"";$("pX").value=w.x;$("pY").value=w.y;$("pW").value=w.cw;$("pH").value=w.ch;$("pColor").value=w.color||"#2f6fed";
}
function setProp(k,v){const w=ws()[sel];if(!w)return;const o={x:w.x,y:w.y,cw:w.cw,ch:w.ch};if(k in o){o[k]=parseInt(v,10);if(isNaN(o[k])||!free(o.x,o.y,o.cw,o.ch,sel)){msg("That does not fit there",1);drawProps();return}}
 if(k==="w"){w.w=v;if(NEEDSRC[v]){if(!w.src&&L.sources.length)w.src=L.sources[0].id;if(!w.src){w.w="text";w.text="Text";msg("Add a value first",1)}}else delete w.src;if(v!=="spark"&&v!=="rings")delete w.src2;if(v!=="rings")delete w.src3;if(w.w==="text"&&!w.text)w.text="Text"}
 else if(k==="src")w.src=v;else if(k==="src2"){if(v)w.src2=v;else delete w.src2}else if(k==="src3"){if(v)w.src3=v;else delete w.src3}else if(k==="text")w.text=v;else if(k==="color")w.color=v;else if(k==="nocolor")delete w.color;else w[k]=o[k];
 mark();drawScreens();
}
/* ---- values ---- */
function newId(){let n=1;while(L.sources.some(s=>s.id==="s"+n))n++;return "s"+n}
function firstDev(){const i=devs.findIndex(d=>d.enabled&&d.host);return "d"+(i<0?1:i+1)}
function addSource(q){
 if(L.sources.length>=16){msg("Up to 16 values",1);return}
 const s={id:newId(),device:firstDev(),kind:q.kind,label:q.label,unit:q.unit,decimals:q.decimals,scale:q.scale};
 if(q.kind==="reg")s.reg=q.reg;else if(q.kind==="api"||q.kind==="apex"||q.kind==="aquarino")s.path=q.path;else{s.pump=q.pump;s.capacityML=q.capacityML}
 L.sources.push(s);sSel=L.sources.length-1;mark();draw();
}
function drawSources(){
 const q=$("quick");if(!q.children.length)QUICK.forEach(x=>{const c=document.createElement("span");c.className="chip";c.textContent="+ "+x.t;c.onclick=()=>addSource(x);q.appendChild(c)});
 const tb=$("srcRows");tb.innerHTML="";
 L.sources.forEach((s,i)=>{const tr=document.createElement("tr");const lv=live[s.id];
  const where=s.kind==="reg"?"register "+s.reg:s.kind==="pump"?"pump "+s.pump:s.kind+" "+(s.path||"");
  tr.innerHTML=`<td><b>${esc(s.label)}</b></td><td>${esc(devName(s.device))}, ${esc(where)}</td><td>${lv?esc(lv.value)+" "+esc(s.unit)+(lv.status!=="ok"?" ("+lv.status+")":""):"<span class=mute>save to see</span>"}</td><td><button class="ghost small">Edit</button></td>`;
  tr.querySelector("button").onclick=()=>{sSel=i;drawSources()};tb.appendChild(tr)});
 const ed=$("srcEd"),s=sSel>=0?L.sources[sSel]:null;ed.classList.toggle("hide",!s);if(!s)return;
 const d=$("sDev");d.innerHTML="";for(let i=0;i<6;i++){const o=devs[i]||{};d.add(new Option("d"+(i+1)+": "+(o.name||"unused")+(o.host?" ("+o.host+")":""),"d"+(i+1)))}d.value=s.device;
 $("sLabel").value=s.label;$("sKind").value=s.kind;$("sReg").value=s.reg==null?"":s.reg;$("sPump").value=s.pump||1;$("sCap").value=s.capacityML||0;
 $("sScale").value=s.scale;$("sDec").value=s.decimals;$("sUnit").value=s.unit||"";
 $("sTarget").value=s.target==null?"":s.target;$("sSpan").value=s.span==null?"":s.span;
 const t=thr(s.id);$("sLow").value=t.low==null?"":t.low;$("sHigh").value=t.high==null?"":t.high;
 let m=0;if(s.alarmMask){for(let b=0;b<32;b++)if(s.alarmMask&(1<<b)){m=b+1;break}}$("sMask").value=m;
 $("sPath").value=s.path||"";const pk=s.kind==="api"||s.kind==="apex"||s.kind==="aquarino";$("sPathBox").classList.toggle("hide",!pk);$("sPathLbl").textContent=s.kind==="apex"?"Apex point":s.kind==="aquarino"?"Aquarino value (object:key)":"GHL API value";$("sPath").setAttribute("list",s.kind==="apex"?"apexPaths":s.kind==="aquarino"?"aqPaths":"apiPaths");$("sBrowse").classList.toggle("hide",s.kind!=="apex");$("sRegBox").classList.toggle("hide",s.kind!=="reg");$("sMaskBox").classList.toggle("hide",s.kind!=="reg");
 $("sPumpBox").classList.toggle("hide",s.kind!=="pump");$("sCapBox").classList.toggle("hide",s.kind!=="pump");
 $("sNote").textContent=s.kind==="pump"?"Percent full = mL left divided by container size. Set Divide by to container size / 100 and Unit to %.":(s.kind==="reg"?"Common registers: pH 10000 (divide by 100), temperature 10008 C or 10013 F (divide by 10).":(s.kind==="api"?"For a ProfiLux 4 or Mitras with the GHL API switched on (set the controller type to ProfiLux 4 / Mitras on the setup page). Sensor numbers start at 0. Values arrive already scaled, so Divide by stays 1. Only read-only values are accepted.":(s.kind==="apex"?"Neptune Apex. Set the controller type to Neptune Apex on the setup page and enter its local login there. Use Browse this Apex to list its probes and outlets (save the controller settings first). Outlet on/off reads 1 or 0.":(s.kind==="aquarino"?"Aquarino KH. Written as object:key, for example home:VAL.Alkalinity.VL or ph:VL. Read-only; Glance never sends commands to the Aquarino.":""))));
}
function editSrc(){
 const s=L.sources[sSel];if(!s)return;
 s.label=$("sLabel").value;s.device=$("sDev").value;s.unit=$("sUnit").value;s.decimals=parseInt($("sDec").value,10)||0;s.scale=parseFloat($("sScale").value)||1;
 if(s.kind==="reg"){s.reg=parseInt($("sReg").value,10)||0;const m=parseInt($("sMask").value,10)||0;if(m>0)s.alarmMask=Math.pow(2,m-1);else delete s.alarmMask}
 if(s.kind==="api"||s.kind==="apex"||s.kind==="aquarino")s.path=$("sPath").value;
 if(s.kind==="pump"){s.pump=parseInt($("sPump").value,10)||1;s.capacityML=parseInt($("sCap").value,10)||0}
 {const tg=$("sTarget").value,sp=$("sSpan").value;if(tg===""){delete s.target;delete s.span}else{s.target=parseFloat(tg);if(sp!==""&&parseFloat(sp)>0)s.span=parseFloat(sp);else delete s.span}}
 L.thresholds=L.thresholds||{};const lo=$("sLow").value,hi=$("sHigh").value;
 if(lo===""&&hi==="")delete L.thresholds[s.id];else{const t={};if(lo!=="")t.low=parseFloat(lo);if(hi!=="")t.high=parseFloat(hi);L.thresholds[s.id]=t}
 mark();
}
function delSource(){
 const s=L.sources[sSel];if(!s)return;
 const used=L.screens.some(sc=>Object.values(sc.profiles).some(a=>a.some(w=>w.src===s.id)));
 if(used&&!confirm("Tiles use this value. Remove them too?"))return;
 L.screens.forEach(sc=>{for(const k in sc.profiles)sc.profiles[k]=sc.profiles[k].filter(w=>w.src!==s.id);for(const k in sc.profiles)sc.profiles[k].forEach(w=>{if(w.src2===s.id)delete w.src2;if(w.src3===s.id)delete w.src3})});
 if(L.thresholds)delete L.thresholds[s.id];L.sources.splice(sSel,1);sSel=-1;sel=-1;mark();draw();
}
function drawDevices(){const t=$("devRows");t.innerHTML="";for(let i=0;i<6;i++){const d=devs[i]||{};t.insertAdjacentHTML("beforeend",`<tr><td>d${i+1}</td><td>${esc(d.name||"")}</td><td>${esc(d.host||"")}${d.enabled?"":" (off)"}</td><td>${d.type===1?"Doser":(d.type===2?"ProfiLux 4 / Mitras (GHL API)":"ProfiLux")}</td></tr>`)}}
function drawDisplay(){$("rot").value=L.rotateSec==null?10:L.rotateSec;const t=$("profRows");t.innerHTML="";PROFS.forEach(p=>t.insertAdjacentHTML("beforeend",`<tr><td>${p.n}</td><td>${p.c} x ${p.r} cells</td></tr>`))}

/* ---- wiring ---- */
$("scrTitle").oninput=e=>{L.screens[si].title=e.target.value;mark();const c=$("scrChips").children[si];if(c)c.textContent=e.target.value||L.screens[si].id};
$("prof").onchange=e=>{pi=parseInt(e.target.value,10);sel=-1;drawScreens()};
$("addScr").onclick=()=>{if(L.screens.length>=6){msg("Up to 6 screens",1);return}let n=1;while(L.screens.some(s=>s.id==="scr"+n))n++;L.screens.push({id:"scr"+n,title:"Screen "+(L.screens.length+1),profiles:{core2:[],aitrip28:[],crowpanel42:[]}});si=L.screens.length-1;sel=-1;mark();draw()};
$("delScr").onclick=()=>{if(L.screens.length<2){msg("Keep at least one screen",1);return}if(!confirm("Delete this screen?"))return;L.screens.splice(si,1);si=0;sel=-1;mark();draw()};
$("copyCore").onclick=()=>{if(pi===0){msg("Pick another display first",1);return}const src=L.screens[si].profiles.core2||[],P=PROFS[pi],out=[];
 src.forEach(w=>{if(w.x+w.cw<=P.c&&w.y+w.ch<=P.r&&!out.some(o=>w.x<o.x+o.cw&&o.x<w.x+w.cw&&w.y<o.y+o.ch&&o.y<w.y+w.ch))out.push(Object.assign({},w))});
 L.screens[si].profiles[P.k]=out;sel=-1;mark();msg(out.length+" of "+src.length+" tiles fit");drawScreens()};
$("pType").onchange=e=>setProp("w",e.target.value);$("pSrc").onchange=e=>setProp("src",e.target.value);$("pSrc2").onchange=e=>setProp("src2",e.target.value);$("pSrc3").onchange=e=>setProp("src3",e.target.value);$("pText").oninput=e=>setProp("text",e.target.value);
$("pX").onchange=e=>setProp("x",e.target.value);$("pY").onchange=e=>setProp("y",e.target.value);$("pW").onchange=e=>setProp("cw",e.target.value);$("pH").onchange=e=>setProp("ch",e.target.value);
$("pColor").oninput=e=>setProp("color",e.target.value);$("pNoColor").onclick=()=>setProp("nocolor");
$("pDel").onclick=()=>{ws().splice(sel,1);sel=-1;mark();drawScreens()};
$("sBrowse").onclick=async()=>{const s=L.sources[sSel];if(!s)return;const n=parseInt(String(s.device).slice(1),10);msg("Reading the Apex...");
 try{const r=await fetch("/api/apex/points?d="+n);const j=await r.json();if(!r.ok){msg("Apex: "+(j.error||"no answer")+". Save the controller settings first.",1);return}
 const dl=$("apexPaths");dl.innerHTML="";j.forEach(p=>{const o=document.createElement("option");o.value=p.id;o.label=p.name+" ("+p.type+(p.value==null?"":", "+p.value)+")";dl.appendChild(o)});
 msg(j.length+" points found. Click the Apex point box and pick one.");$("sPath").focus()}catch(e){msg("Could not reach the Glance",1)}};
["sLabel","sDev","sReg","sPump","sCap","sScale","sDec","sUnit","sLow","sHigh","sTarget","sSpan","sMask","sPath"].forEach(id=>$(id).onchange=()=>{editSrc();draw()});
$("sDone").onclick=()=>{sSel=-1;drawSources()};$("sDel").onclick=delSource;
$("rot").onchange=e=>{L.rotateSec=Math.max(0,Math.min(120,parseInt(e.target.value,10)||0));mark()};
$("exp").onclick=()=>{const a=document.createElement("a");a.href=URL.createObjectURL(new Blob([JSON.stringify(L,null,1)],{type:"application/json"}));a.download="glance-layout.json";a.click()};
$("imp").onclick=()=>$("impFile").click();
$("impFile").onchange=async e=>{const f=e.target.files[0];if(!f)return;try{const j=JSON.parse(await f.text());if(j.version!==2||!Array.isArray(j.screens))throw 0;L=j;si=0;sel=-1;sSel=-1;mark();draw();msg("Loaded. Press Save to put it on the Glance.")}catch(x){msg("That is not a Glance layout file",1)}e.target.value=""};
$("reset").onclick=async()=>{if(!confirm("Remove the saved layout and show the original home screen?"))return;await fetch("/api/layout/reset",{method:"POST"});await load();msg("Original home screen restored")};
$("reload").onclick=()=>{if(!dirty||confirm("Throw away your changes?"))load()};
$("save").onclick=async()=>{
 $("save").disabled=true;msg("Saving...");
 try{const r=await fetch("/api/layout",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(L)});const j=await r.json();
  if(j.ok){dirty=false;msg("Saved. The Glance is showing it now.");$("state").textContent="A custom layout is on the Glance now.";setTimeout(pollLive,2000)}else msg("Not saved: "+(j.error||"unknown problem"),1)}
 catch(e){msg("Could not reach the Glance",1)}
 $("save").disabled=false;
};
window.onbeforeunload=()=>dirty?"x":undefined;
setInterval(pollLive,10000);
load();
</script></body></html>)HTML";
