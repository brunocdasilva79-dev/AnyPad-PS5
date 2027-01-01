/* SPDX-License-Identifier: GPL-3.0-or-later
 * Editor por controle. O teste usa o mesmo isolamento do painel do AnyPad.
 * Só uma gravação confirmada pelo ELF altera o perfil exibido como salvo.
 */
(() => {
"use strict";
const tx=window.AP31Text;
if(!tx)return;
const messages=tx[LANG]||tx[LANG==="es-419"?"es":LANG==="pt-PT"?"pt-BR":"en"]||tx["pt-BR"];
const t=tx.t=k=>FB(messages[tx.ids.indexOf(k)]||k,messages===tx.en);
const root=$("t-perfil"), id=k=>"a31-"+k, node=k=>$(id(k));
const icons={
 gyro:'<circle cx="12" cy="12" r="3"/><ellipse cx="12" cy="12" rx="10" ry="5" transform="rotate(-33 12 12)"/><path d="M7 4Q10 0 16 9T17 20Q13 23 8 15T7 4Z"/>',
 home:'<path d="m3 10 9-8 9 8v10a1 1 0 0 1-1 1h-5v-7H9v7H4a1 1 0 0 1-1-1Z"/>',
 arcade:'<circle cx="9" cy="5" r="3"/><path d="M9 8v7m-4-3H4l-2 5v4h20v-4l-2-5H13M2 17h20m-4-3h.01M15 14h.01"/>',
 back:'<path d="m15 5-7 7 7 7"/>', remove:'<path d="m6 6 12 12m0-12L6 18"/>',
 add:'<path d="M5 12h14M12 5v14"/>',save:'<path d="m4 13 5 5L20 6"/>',
 test:'<path d="M4 9V4h5m6 0h5v5m0 6v5h-5m-6 0H4v-5"/><circle cx="12" cy="12" r="3"/>',
 record:'<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="4" fill="currentColor"/>',
 center:'<circle cx="12" cy="12" r="7"/><path d="M12 2v5m0 10v5M2 12h5m10 0h5"/>',
 next:'<path d="m6 12 12 0m-5-5 5 5-5 5"/>'
};
const sections=["gyro","home","arcade"];
const panelKeys=[15,12,11,10,14,13,9,8],arrowKeys=[4,5,6,7];
const physicalNames=["Create","L3","R3","Options","↑","→","↓","←","L2","R2","L1","R1","△","○","✕","□","Touchpad"];
const formats=["—","DualShock 4","DualSense","Switch","HID","Steam Controller","Sixaxis","Joy-Con R"];
const amin=[0,1,2,2],amax=[0,1,4,8];
const ps=65536,hidStart=17;
let state=null,epoch=0,timer=0,homeTimer=0,lastFocus=null,liveMark=0;
function make(tag,cls="",text,key){
 const n=el(tag,cls,text);
 if(key)n.id=id(key);
 return n;
}
function setText(key,value){
 const n=node(key);
 if(n&&n.textContent!==String(value))n.textContent=value;
}
function ico(which){
 const svg=document.createElementNS("http://www.w3.org/2000/svg","svg");
 svg.setAttribute("viewBox","0 0 24 24");
 svg.setAttribute("aria-hidden","true");
 svg.classList.add("ico");
 svg.innerHTML=icons[which]||"";
 return svg;
}
function button(key,cls,action,icon,ref){
 const b=make("button",cls,undefined,ref);
 b.type="button";
 if(icon)b.appendChild(ico(icon));
 if(key)b.appendChild(el("span","",t(key)));
 b.onclick=action;
 return b;
}
function hint(key,ref){
 return make("p","hint",key?t(key):"",ref);
}
function row(...children){
 const r=el("div","row a31-row");r.append(...children);return r;
}
function title(key,which){
 const h=el("h2");h.append(ico(which),el("span","",t(key)));return h;
}
function select(name,choices,value,action,ref){
 const sel=make("select","","",ref);
 sel.setAttribute("aria-label",t(name));
 for(const [v,k] of choices)sel.appendChild(new Option(k,String(v)));
 sel.value=String(value);
 sel.onchange=()=>action(+sel.value);
 return sel;
}
function field(key,control){
 const lab=el("label","a31-field");lab.append(el("span","",t(key)),control);return lab;
}
function check(label,on,action,ref){
 const control=make("input","a31-check",undefined,ref);
 control.type="checkbox";control.checked=!!on;
 control.onchange=()=>action(control.checked);
 const lab=el("label","a31-checkline");
 lab.append(control,el("span","",t(label)));return lab;
}
function range(key,min,max,step,value,label,action){
 const field=el("label","a31-range");
 const reading=make("output","",label(value),key+"Value");
 const input=make("input","",undefined,key);
 input.type="range";input.min=min;input.max=max;input.step=step;input.value=value;
 input.setAttribute("aria-label",t(key));
 input.oninput=()=>{reading.textContent=label(+input.value);action(+input.value)};
 field.append(el("span","",t(key)),reading,input);return field;
}
function options(keys){return keys.map((k,i)=>[i,t(k)])}
function keyName(i){return i<hidStart?physicalNames[i]:"B"+(i-hidStart+1)}
function inputs(available){
 const values=physicalNames.map((k,i)=>[i,k]);
 for(let i=0;i<32;i++)if(available&(1<<i))values.push([i+hidStart,keyName(i+hidStart)]);
 return values;
}
function unpack(hex){
 if(!/^[a-f0-9]{140}$/.test(hex))throw Error("config");
 const bytes=hex.match(/../g).map(s=>parseInt(s,16));
 const u16=n=>bytes[n]+256*bytes[n+1];
 return {home:bytes[0],keys:bytes.slice(2,2+bytes[1]),long:bytes[10],stick:bytes[11]&15,
  lever:bytes[11]>>4,mode:bytes[12],invert:bytes[13],autoZero:bytes[14],map:bytes.slice(15,64),
  gain:u16(64),dead:u16(66),interval:u16(68)};
}
function pack(c){
 const b=[c.home,c.keys.length,...c.keys];
 while(b.length<10)b.push(0);
 b.push(c.long,c.stick|(c.lever<<4),c.mode,c.invert,c.autoZero,...c.map);
 for(const v of [c.gain,c.dead,c.interval])b.push(v&255,v>>8);
 return b.map(v=>v.toString(16).padStart(2,"0")).join("");
}
const newConfig=()=>({home:0,keys:[],long:0,stick:0,lever:0,mode:0,invert:0,autoZero:1,
 map:Array(49).fill(0),gain:100,dead:20,interval:700});
function chordAliasConflict(keys){
 const b=(state&&state.last&&state.last.binds)||[];
 let names=0,aliases=0;
 for(const k of keys){
  if(k<hidStart)names|=1<<(k===16?20:k);
  else aliases|=(b[k-hidStart]||0);
 }
 return !!(names&aliases);
}
function valid(c){
 return c.keys.length>=amin[c.home]&&c.keys.length<=amax[c.home]&&
   !(c.home===2&&(new Set(c.keys).size!==c.keys.length||chordAliasConflict(c.keys)));
}
function dirty(){return !!(state&&state.cfg&&state.saved&&pack(state.cfg)!==state.saved)}
function label(b,k){const s=b.querySelector("span");if(s&&s.textContent!==t(k))s.textContent=t(k)}
function status(key,kind=""){
 const note=node("note");
 if(!note)return;
 note.textContent=key?t(key):"";note.dataset.kind=kind;
}
function enable(){
 if(!state||!node("save"))return;
 const calibrating=state.last.cal===1;
 const block=state.block||state.writing||!!state.learn||state.testPending;
 // Não perder edições se a calibração concluir no meio de uma alteração.
 node("edit").toggleAttribute("inert",state.writing||calibrating||state.testPending);
 const diff=dirty();
 root.classList.toggle("pending",diff);
 root.classList.toggle("capturing",!!state.learn);
 node("save").disabled=block||calibrating||!diff||!valid(state.cfg);
 node("undo").disabled=block||!diff;
 node("reset").disabled=block||calibrating;
 node("test").disabled=block;
 label(node("test"),state.last.test?"endtest":"test");
 if(node("calibrate"))node("calibrate").disabled=block||!state.last.sensor||state.last.cal===1||diff;
 if(node("center"))node("center").disabled=block||!state.last.sensor||state.last.cal===1||diff;
 if(node("zero"))node("zero").disabled=block||diff||state.last.cal===1;
}
function change(){
 status(dirty()?"unsaved":"ok");
 enable();
}
function shortcuts(c,slot){
 if(c.querySelector(".a31-shortcuts"))return;
 // No cartão, os nomes dizem o que cada um ajusta. No editor, o título já diz.
 const group=el("div","a31-shortcuts"),name={gyro:"motion",home:"homeButton",arcade:"arcadeButtons"};
 for(const key of sections){
  const b=button(name[key],"a31-pick",()=>open(slot,key,b),key);
  b.setAttribute("aria-label",t(name[key])+" · J"+(slot+1));
  b.dataset.area=key;
  group.appendChild(b);
 }
 c.append(el("div","a31-adjust",t("adjust")),group);
}
function closeState(){
 if(state&&preview&&preview.close)preview.close();
 ++epoch;
 clearTimeout(timer);clearTimeout(homeTimer);
 if(state&&state.ownsTest&&TM.on&&TM.slot===state.slot)testOff(3,true);
 state=null;
 root.replaceChildren();
}
function leave(which){
 if(state&&(state.writing||state.testPending))return false;
 if(dirty()&&!confirm(t("discard")))return false;
 closeState();
 if(which==="pads"&&lastFocus)requestAnimationFrame(()=>{if(lastFocus.isConnected)lastFocus.focus()});
 return true;
}
function alerts(msg){
 root.classList.remove("pending","capturing");
 const box=make("section","a31-alert"),text=hint(msg);
 text.setAttribute("role","status");
 box.append(text,button("back","b c",()=>show("pads"),"back"));
 if(msg==="network"||msg==="stale")box.appendChild(button("reload","b p",()=>open(state.slot,state.area,lastFocus),"", "reload"));
 root.replaceChildren(box);
}
function fail(msg){
 if(!state)return;
 stopLearn(false);
 if(state.ownsTest&&TM.on&&TM.slot===state.slot){testOff(3,true);state.ownsTest=false}
 state.block=true;
 if(msg==="changed"||msg==="missing"||msg==="stale"){state.saved="";state.cfg=null}
 alerts(msg);clearTimeout(timer);
}
async function open(slot,area,focus){
 if(state&&state.cfg&&dirty()&&!confirm(t("discard")))return;
 closeState();
 lastFocus=focus;
 const me=state={slot,area,writing:false,block:false,testPending:false,ownsTest:false,learn:null,
   name:OFF?t("local"):(lastPads.find(p=>p.slot===slot+1)||{}).profile||t("unit")};
 show("perfil");
 alerts("loading");
 try{
  const r=OFF?preview.read():await api("GET","/api/perfil?slot="+slot);
  if(me!==state)return;
  if(!r.ok||!r.active)return fail("missing");
  liveMark=0;
  me.last=r;me.saved=r.config;me.cfg=unpack(r.config);
  me.sid=r.sid;me.rev=r.rev;me.hits=r.hits;me.choice=r.available?17+first(r.available):14;
  build();
  if(r.readError)status("errorFile","warn");
  poll();
 }catch(e){if(me===state)fail("network")}
}

function build(){
 const r=state.last;
 root.replaceChildren();
 const top=el("div","a31-top");
 const ident=el("div","a31-identity");
 ident.dataset.p=String(state.slot+1);
 const text=el("div","a31-info");
 const name=make("h2","",state.name,"name");
 name.tabIndex=-1;
 const code=[r.vid,r.pid].map(x=>x.toString(16).padStart(4,"0").toUpperCase()).join(" · ");
 text.append(name,el("div","meta",OFF?t("demo"):(r.usb?"USB":"Bluetooth")+"  ·  "+code+
  (r.seats>1?"  ·  "+t("side")+" "+(r.sub+1):"")));
 ident.append(el("span","slot","J"+(state.slot+1)),text);
 const group=make("div","a31-shortcuts",undefined,"sections");
 for(const k of sections){
  const b=button(k,"a31-pick",()=>switchTo(k),k);
  b.dataset.area=k;
  group.appendChild(b);
 }
 const test=button("test","b c",()=>toggleTest(), "test","test");
 if(OFF)test.hidden=true;
 top.append(button("back","b a31-back",()=>show("pads"),"back","back"),ident,group,test);
 const main=el("div","a31-layout");
 const live=make("section","a31-live i-t",undefined,"live");
 live.dataset.p=String(state.slot+1);
 const edit=make("section","a31-edit",undefined,"edit");
 main.append(live,edit);
 const footer=el("div","a31-footer");
 const note=make("span","a31-note",t("ok"),"note");note.setAttribute("role","status");
 footer.append(button("reset","b small d",()=>{if(confirm(t("resetQ")))postAction("defaults")},"","reset"),
   note,button("undo","b small",undo,"","undo"),button("save","b p",()=>postAction("save"),"save","save"));
 root.append(top,main,footer);
 switchTo(state.area);
 node("name").focus({preventScroll:true});
}
function switchTo(k){
 if(!state||state.writing||state.testPending)return;
 stopLearn(false);
 const old=state.area;
 if(old!==k&&preview&&preview.pause)preview.pause();
 state.area=k;
 for(const b of node("sections").children)b.setAttribute("aria-pressed",String(b.dataset.area===k));
 const live=node("live"),edit=node("edit");
 live.replaceChildren();edit.replaceChildren();
 root.dataset.area=k;
 const head=el("div","a31-livehead");
 head.append(title(k==="gyro"?"live":k==="arcade"?"arcadePanel":"livePad",k),make("span","a31-tag","", "badge"));
 live.appendChild(head);
 if(k==="gyro")buildMotion(live,edit);
 if(k==="home")buildHome(live,edit);
 if(k==="arcade")buildArcade(live,edit);
 if(OFF)preview.controls(live,k);
 else live.appendChild(hint(state.last.test?"testHelp":"useTest","testHint"));
 if(old!==k)status(dirty()?"unsaved":"ok");
 updateLive();
 enable();
}
function undo(){
 state.cfg=unpack(state.saved);
 switchTo(state.area);
 change();
}
function isLive(me){return state===me&&!me.block&&tab==="perfil"}
function afterRequest(r){
 if(!r.ok){
  if(["stale","changed"].includes(r.error))fail(r.error);
  else status(r.error==="request"?"config":r.error,"warn");
  return false;
 }
 if(!r.active||r.sid!==state.sid){fail("changed");return false}
 const prev=state.last;
 if(OFF&&r.rev!==state.rev&&r.config===state.saved)state.rev=r.rev;
 if(r.rev!==state.rev){
  if(dirty()&&!state.writing){fail("stale");return false}
  state.saved=r.config;state.cfg=unpack(r.config);state.rev=r.rev;
  state.last=r;
  if(!state.writing){
   switchTo(state.area);
  }
 }
 state.last=r;
 if(!state.writing&&prev.cal===1&&r.cal>1){
  status(["","","calibrated","moving","sensor","write"][r.cal]||"sensor",r.cal===2?"ok":"warn");
 }
 if(!state.writing&&!state.learn&&!state.testPending&&(r.available!==prev.available||r.native!==prev.native||r.arcade!==prev.arcade||
  r.hold!==prev.hold||r.holdTaken!==prev.holdTaken)){
  if(!prev.available&&r.available&&state.choice===14)state.choice=17+first(r.available);
  switchTo(state.area);
 }
 return true;
}
async function postAction(op){
 const me=state;
 if(!me||me.writing||me.block||me.learn||me.testPending||me.last.cal===1)return;
 me.writing=true;
 node("edit").setAttribute("inert","");
 status("saving");enable();
 ++epoch;
 clearTimeout(timer);
 let good=false;
 try{
  let req="/api/perfil?slot="+me.slot+"&sid="+me.sid+"&rev="+me.rev+"&do="+op;
  if(op==="save")req+="&v="+pack(me.cfg);
  const r=OFF?preview.post(op,me.cfg):await api("POST",req);
  if(!isLive(me))return;
  good=afterRequest(r);
  if(!good)return;
  if(op==="center")status("centered","ok");
  else if(op==="calibrate")status("busy");
  else status(OFF?"localSaved":"saved","ok");
 }catch(e){if(isLive(me))status("network","warn")}
 finally{
  me.writing=false;
  if(isLive(me)){
   node("edit").removeAttribute("inert");
   if(good)switchTo(me.area);
   enable();queue(70);
  }
 }
}
function queue(delay){
 clearTimeout(timer);
 if(state&&!state.writing&&!state.testPending&&!state.block&&!document.hidden)timer=setTimeout(poll,delay);
}
async function poll(){
 const me=state;
 if(!me||me.block||me.writing||me.testPending||document.hidden||tab!=="perfil")return;
 const ticket=++epoch;
 try{
  const r=OFF?preview.read():await api("GET","/api/perfil?slot="+me.slot+(me.learn?"&listen=1":""));
  if(!isLive(me)||epoch!==ticket)return;
  if(!afterRequest(r))return;
  if(me.lost){status(dirty()?"unsaved":"ok");me.lost=false}
  if(me.learn)readEdges(r);
  if(TM.on&&TM.slot===me.slot&&!r.test&&!me.testPending)testOff(1,false);
  if(!r.test&&!me.testPending)me.ownsTest=false;
  updateLive();enable();
 }catch(e){
  if(isLive(me)&&ticket===epoch){
   me.lost=true;stopLearn(false);status("network","warn");
   setText("badge",t("network"));
  }
 }finally{if(isLive(me)&&ticket===epoch)queue(me.lost?900:me.learn?75:me.area==="gyro"&&me.last.sensor?65:140)}
}
document.addEventListener("visibilitychange",()=>{
 if(!state)return;
 if(document.hidden){
  if(preview&&preview.pause)preview.pause();
  ++epoch;clearTimeout(timer);stopLearn(false);
  if(state.ownsTest&&TM.on&&TM.slot===state.slot){testOff(3,true);state.ownsTest=false}
 }else queue(0);
});
async function toggleTest(force){
 const me=state;
 if(!me||me.testPending||me.writing||me.block)return false;
 if(OFF)return true;
 ++epoch;clearTimeout(timer);
 me.testPending=true;enable();
 try{
  if(me.last.test&&!force){
   if(TM.on&&TM.slot===me.slot)await testOff(3,true);
   else await api("POST","/api/testmode?slot="+me.slot+"&on=0");
   me.ownsTest=false;me.last.test=0;
   return false;
  }
  if(TM.on&&TM.slot===me.slot&&me.last.test)return true;
  if(TM.on)await testOff(3,true);
  if(!isLive(me))return false;
  $("pslot").value=String(me.slot);srcSync();
  await $("tstart").onclick();
  if(!isLive(me)){
   if(TM.on&&TM.slot===me.slot)await testOff(3,true);
   return false;
  }
  if(!TM.on||TM.slot!==me.slot)throw Error("test");
  me.ownsTest=true;me.last.test=1;
  return true;
 }catch(e){if(isLive(me))status("learnFail","warn");return false}
 finally{
  me.testPending=false;
  if(isLive(me)){enable();updateLive();queue(0)}
 }
}

function buildMotion(live,edit){
 const c=state.cfg;
 const gauge=make("div","a31-horizon",undefined,"dial");
 const sky=make("div","a31-sky",undefined,"sky"),globe=el("div","a31-globe");
 const pitch=el("div","a31-pitch");
 for(let i=-3;i<=3;i++)pitch.appendChild(el("i"));
 sky.append(pitch);
 globe.append(sky,el("i","a31-reticle"));
 const needle=make("i","a31-pointer",undefined,"needle");
 const azimuth=el("div","a31-compass");
 azimuth.appendChild(needle);
 gauge.append(globe,azimuth);
 for(const [i,x] of ["0°","90°","180°","270°"].entries())gauge.append(el("span","a31-bearing b"+i,x));
 gauge.setAttribute("aria-hidden","true");
 const axes=el("div","a31-rates");
 ["tilt","turn","roll"].forEach((name,i)=>{
  const label=el("span","a31-axis-name");
  label.append(el("b","","XYZ"[i]),el("span","",t(name)));
  const meter=el("div","a31-meter");
  meter.appendChild(make("i","",undefined,"bar"+i));
  const block=el("div","a31-rate");
  block.append(label,make("strong","",undefined,"rate"+i),meter);
  axes.appendChild(block);
 });
 live.append(gauge,axes,make("div","a31-accel",undefined,"accel"),hint("","state"));
 edit.className="a31-edit i-v";
 edit.append(title("motion","gyro"));
 const mode=select("sensorMode",[[0,t("auto")],[1,t("off")],[2,"DualShock 4"],[4,"Switch Pro"]],
 c.mode===3?0:c.mode,v=>{c.mode=v;change();motionOptions()},"mode");
 edit.append(field("sensorMode",mode),hint("compat","compat"));
 const body=make("div","a31-settings",undefined,"settings");
 body.append(range("gain",25,300,1,c.gain,v=>v+"%",v=>{c.gain=v;change()}),
  range("dead",0,500,1,c.dead,v=>nf(v/100,2)+" °/s",v=>{c.dead=v;change()}));
 const invert=el("div","a31-field");
 invert.append(el("span","",t("invert")),row(...[0,1,2].map(i=>check("XYZ"[i],c.invert&(1<<i),on=>{
  c.invert=on?c.invert|(1<<i):c.invert&~(1<<i);change()
 },"invert"+i))));
 body.append(invert,check("autoZero",c.autoZero,on=>{c.autoZero=+on;change()},"auto"),hint("autoDetail"));
 const calibration=el("div","a31-calibration");
 const calBtns=row(button("calibrate","b c",()=>postAction("calibrate"),"gyro","calibrate"),
                   button("center","b",()=>postAction("center"),"center","center"));
 const clear=button("clearCal","b d small",()=>postAction("zero"),"","zero");
 clear.hidden=true;calBtns.appendChild(clear);
 const progress=make("progress","",undefined,"progress");
 progress.max=100;progress.hidden=true;progress.setAttribute("aria-label",t("busy"));
 const msg=hint("still","calMsg");msg.setAttribute("role","status");
 calibration.append(calBtns,progress,msg);
 body.append(calibration);edit.append(body);
 motionOptions();
}
function motionOptions(){
 node("compat").hidden=state.cfg.mode<2||state.cfg.mode===3;
 node("settings").hidden=state.cfg.mode===1;
}
function updateMotion(r){
 const active=!!r.sensor,mode=unpack(r.config).mode;
 setText("badge",active?formats[r.source]:mode===1?t("off"):t("sensor"));
 node("badge").dataset.ok=active?"1":"0";
 node("dial").classList.toggle("inactive",!active);
 const [x,y,z,w]=r.pose.map(v=>v/10000);
 const pitch=Math.asin(Math.max(-1,Math.min(1,2*(x*w-y*z))));
 const roll=Math.atan2(2*(x*y+z*w),1-2*(x*x+z*z));
 const yaw=Math.atan2(2*(x*z+y*w),1-2*(x*x+y*y));
 node("sky").style.transform="rotate("+(-roll).toFixed(4)+"rad) translateY("+(pitch*10).toFixed(3)+"%)";
 node("needle").style.transform="rotate("+yaw.toFixed(4)+"rad)";
 for(let i=0;i<3;i++){
  const v=r.gyro[i]/1000;
  setText("rate"+i,active?nf(v,1)+"°/s":"—");
  const bar=node("bar"+i);
  bar.style.transform="scaleX("+Math.min(1,Math.abs(v)/160).toFixed(3)+")";
  bar.classList.toggle("neg",v<0);
 }
 setText("accel",active?t("accel")+"   "+r.accel.map(v=>nf(v/1000,2)).join("  ·  ")+" g":"");
 let message=!active?(mode===1?"off":"basic"):r.source===6?"axisOnly":"connected";
 if(active&&r.autoReady)message="correction";
 if(active&&r.bias.some(Boolean))message="manual";
 let note=t(message);
 if(active&&r.source===6&&message!=="axisOnly")note+=" · "+t("axisOnly");
 if(active&&r.factory)note+=" · "+t("factory");
 setText("state",note);
 const cal=["still","busy","calibrated","moving","sensor","write"][r.cal]||"still";
 node("calMsg").dataset.kind=r.cal>=3?"warn":"";
 setText("calMsg",t(cal));
 node("zero").hidden=!r.bias.some(Boolean);
 node("progress").hidden=r.cal!==1;
 node("progress").value=r.progress;
}
function first(mask){for(let i=0;i<32;i++)if(mask&(1<<i))return i;return -1}
function names(mask,numbered=0){
 const labels=[];
 for(let i=0;i<17;i++)if(mask&(1<<(i===16?20:i)))labels.push(keyName(i));
 if(mask&ps)labels.push("PS");
 for(let i=0;i<32;i++)if(numbered&(1<<i))labels.push(keyName(i+17));
 return labels.join(" + ")||"—";
}
function physical(live){
 for(const [label,ref] of [["pressed","input"],["out","output"]]){
  const x=el("div","a31-values");
  x.append(el("span","",t(label)),make("strong","",undefined,ref));live.appendChild(x);
 }
}
function buildHome(live,edit){
 const c=state.cfg;
 const {stage,d}=makeStage(state.slot+1);
 state.drawing=d;
 live.append(stage);physical(live);
 const r=state.last;
 edit.className="a31-edit i-v";
 edit.append(title("homeMode","home"),hint(!r.native?"fallback":r.hold||r.holdTaken?"maybeHelp":"nativeHelp"));
 const modes=make("div","a31-modes",undefined,"modes");
 for(const [value,key] of ["auto","one","chord","sequence"].entries()){
  const b=button(key,"a31-mode",()=>{
   stopLearn(false);
   if(c.home===value)return;
   c.home=value;c.keys=[];
   drawHome();change();
  });
  b.dataset.value=value;
  modes.appendChild(b);
 }
 edit.append(modes,make("div","a31-keys",undefined,"keys"));
 drawHome();
}
function addStep(k){
 const c=state.cfg;
 if(c.home===2&&(c.keys.includes(k)||chordAliasConflict([...c.keys,k]))){status("duplicate","warn");return false}
 if(c.keys.length<amax[c.home]){
  c.keys.push(k);drawHome();change();return true;
 }
 return false;
}
/* Controle sem Home. O módulo informa quais teclas o modo automático usa. */
function drawAuto(box){
 const c=state.cfg,r=state.last,cube=r.proto===9;
 const pair=(cube?"Z":"SELECT")+" + START";
 const badge=text=>{
  const b=el("div","a31-native");
  b.append(ico("home"),el("strong","",text));box.appendChild(b);
 };
 if(r.hold){badge(pair+" · 1 s");box.appendChild(hint("holdHelp"))}
 if(r.holdTaken)box.appendChild(hint("holdTaken"));
 if(!r.native){if(!cube)badge("L3 + R3   /   L3 + △")}
 else if(!r.hold&&!r.holdTaken){badge(t("native"));return}
 /* Só sugerir setas quando a página sabe que o módulo as recebe. Em uma
  * placa ainda não configurada, a alavanca chega como analógico. */
 const arrows=r.arcade||c.stick>1||(!c.stick&&c.lever)||(r.usb&&r.proto!==6);
 const ready=make("div","row a31-row a31-preset",undefined,"ready");
 const offer=(text,home,keys)=>{
  const b=button("","b c small",()=>{
   c.home=home;c.keys=keys;drawHome();change();
   if(!keys.length)learn("home");
  });
  b.textContent=text;ready.appendChild(b);return b;
 };
 if(!r.holdTaken)offer(pair,2,[cube?11:0,3]).dir="ltr";
 offer((arrows?"↓ ↑ ↓ ↑":"L1 R1 L1 R1")+" START",3,[...(arrows?[6,4,6,4]:[10,11,10,11]),3]).dir="ltr";
 offer(t("recordMine"),3,[]);
 const area=el("div");
 area.append(el("h3","",t("ready")),ready);
 box.appendChild(area);
 if(!cube&&!r.holdTaken)box.appendChild(hint("readyHelp"));
}
function drawHome(){
 const c=state.cfg;
 for(const b of node("modes").children){
  b.disabled=!!state.learn;
  b.setAttribute("aria-pressed",String(+b.dataset.value===c.home));
 }
 const box=node("keys");box.replaceChildren();
 const keyRow=el("div","a31-steps");
 const max=amax[c.home];
 if(c.home===0){
  drawAuto(box);return;
 }
 box.append(hint(["","oneHelp","chordHelp","sequenceHelp"][c.home]));
 const allInputs=inputs(state.last.available);
 for(let i=0;i<c.keys.length;i++){
  if(i)keyRow.appendChild(el("span","a31-join",c.home===2?"+":"→"));
  const k=c.keys[i];
  const chip=button("","a31-chip",()=>{c.keys.splice(i,1);drawHome();change()});
  chip.setAttribute("aria-label",t("remove")+" "+keyName(k)+" · "+t("step")+" "+(i+1));
  chip.append(el("span","",keyName(k)),ico("remove"));
  chip.disabled=!!state.learn;
  keyRow.appendChild(chip);
 }
 if(c.keys.length<max)keyRow.appendChild(el("span","a31-next",t(c.home===1?"button":"step")+(c.home===1?"":" "+(c.keys.length+1))));
 box.appendChild(keyRow);
 if(state.learn){
  box.append(row(button("finish","b c",()=>stopLearn(true),"save","finish"),
                 button("cancel","b",()=>stopLearn(false),"","cancel")),hint("listening","listening"));
  return;
 }
 if(c.keys.length<max){
  const setKey=select("button",allInputs,state.choice,v=>{state.choice=v},"key");
  const add=button("add","b",()=>addStep(+setKey.value),"add","add");
  box.appendChild(row(setKey,add));
 }
 const actions=row(button("record","b c",()=>learn("home"),"record","record"));
 if(c.keys.length)actions.appendChild(button("clear","b small",()=>{c.keys=[];drawHome();change()},"","clear"));
 box.appendChild(actions);
 if(c.home===3)box.appendChild(range("timeout",200,2000,50,c.interval,v=>v+" ms",v=>{c.interval=v;change()}));
 box.append(check("hold",c.long,on=>{c.long=+on;change()},"hold"),hint(c.long?"long":"short","durationHint"));
 node("hold").addEventListener("change",()=>setText("durationHint",t(c.long?"long":"short")));
}

function buildArcade(live,edit){
 const c=state.cfg,r=state.last;
 const deck=el("div","a31-deck");
 const joystick=el("div","a31-stick");
 const stem=make("div","a31-stick-top",undefined,"stickTop");
 joystick.append(stem);
 const buttons=el("div","a31-fight");
 for(const i of panelKeys){
  const cap=el("span","a31-cap",keyName(i));
  cap.dataset.key=i;
  buttons.appendChild(cap);
 }
 deck.append(joystick,buttons);
 live.append(deck);
 if(r.seats>1){
  const seats=hint("","seats");
  seats.textContent=r.seats+" "+t("seats");live.append(seats);
 }
 if(r.available){
  const grid=make("div","a31-raw",undefined,"raw");
  for(let i=0;i<32;i++)if(r.available&(1<<i)){
   const b=button("","a31-raw-key",()=>choose(i+17));
   b.textContent=keyName(i+17);b.dataset.raw=i;
   grid.appendChild(b);
  }
  live.append(grid);
 }
 physical(live);
 edit.className="a31-edit i-o";
 edit.append(title("lever","arcade"));
 const stick=select("to",options(["auto","off","dpad","left","right","both"]),c.stick,v=>{
  c.stick=v;stickText();change()
 },"stick");
 const src=select("from",options(["auto","onlyKeys","left","right"]),c.lever,v=>{
  c.lever=v;stickText();change()
 },"leverFrom");
 const route=el("div","a31-map a31-route");
 route.append(field("from",src),ico("next"),field("to",stick));
 edit.append(route,hint("","leverHint"));
 stickText();
 const remap=make("div","a31-remap",undefined,"remap");
 const label=el("h3","",t("remap"));
 const detect=button("detected","b c small",()=>learn("arcade"),"test","detect");
 const head=row(label,detect);head.classList.add("a31-space");
 const flow=el("div","a31-map");
 const from=select("from",inputs(r.available),state.choice,v=>choose(v),"from");
 const dest=[[0,t("free")],...physicalNames.map((v,i)=>[i+1,v]),[18,t("off")]];
 const to=select("to",dest,c.map[state.choice],v=>{c.map[state.choice]=v;rules();change()},"to");
 flow.append(field("from",from),ico("next"),field("to",to));
 remap.append(head,hint(r.available?"mapHint":"mapBase","mapHint"),flow,
              make("div","a31-rules",undefined,"rules"),hint("","conflict"));
 const guide=make("div","a31-guide",undefined,"guide");
 guide.hidden=true;
 const actions=row(button("eight","b c small",()=>learn("panel"),"arcade","eight"),
  button("arrows","b c small",()=>learn("arrows"),"add","arrows"));
 actions.classList.add("a31-preset");
 remap.appendChild(actions);
 edit.append(remap,guide);
 choose(state.choice);
}
function stickText(){
 const c=state.cfg,r=state.last,automatic=!c.stick&&!c.lever;
 node("leverFrom").disabled=c.stick===1;
 /* O módulo só observa a alavanca de quem tem botões numerados. */
 setText("leverHint",t(c.stick===1||(automatic&&!r.arcade)?automatic&&r.available?"leverWait":"normal":
  automatic?"arcadeAuto":c.lever===1?"onlyKeysHelp":"arcadeHelp"));
}
function choose(k){
 if(!state||state.area!=="arcade")return;
 state.choice=k;
 node("from").value=String(k);
 node("to").value=String(state.cfg.map[k]);
 rules();
}
function rules(){
 const c=state.cfg,build=node("rules");
 build.replaceChildren();
 for(let i=0;i<c.map.length;i++){
  if(!c.map[i])continue;
  const item=el("div","a31-rule");
  const text=keyName(i)+"  →  "+(c.map[i]===18?t("off"):keyName(c.map[i]-1));
  const selectRule=button("","a31-entry",()=>choose(i));
  selectRule.textContent=text;
  const clear=button("","a31-remove",()=>{c.map[i]=0;choose(state.choice);change()},"remove");
  clear.setAttribute("aria-label",t("remove")+" "+text);
  item.append(selectRule,clear);build.append(item);
 }
 for(const b of node("live").querySelectorAll("[data-raw]"))b.setAttribute("aria-pressed",String(state.choice===17+Number(b.dataset.raw)));
 setText("conflict",reserved(state.choice)?t("conflict"):"");
}
function reserved(k){
 const c=state.cfg,b=state.last.binds||[];
 if(c.keys.includes(k))return true;
 return c.keys.some(v=>{
  if(v<17&&k>=17)return !!(b[k-17]&(1<<(v===16?20:v)));
  if(k<17&&v>=17)return !!(b[v-17]&(1<<(k===16?20:k)));
  return false;
 });
}

function renewCapture(me){
 clearTimeout(homeTimer);
 homeTimer=setTimeout(()=>{
  if(isLive(me)&&me.learn){stopLearn(false);status("recordEnd","warn")}
 },20000);
}
function drawGuide(job){
 const box=node("guide"),pos=job.list.length,n=job.steps.length;
 const key=job.steps[pos];
 box.replaceChildren();
 const valid=job.list.some(k=>k!==null);
 const heading=el("div","a31-guidehead");
 const step=el("strong","",t("step")+" "+(pos+1)+" / "+n);
 const target=el("span","a31-target",keyName(key));
 target.dir="ltr";
 heading.append(step,target);
 heading.setAttribute("aria-live","polite");
 box.append(heading,hint(job.waiting?"testFirst":"guideHelp","guideText"));
 const grid=el("div","a31-board");
 for(const [i,k] of job.steps.entries()){
  const chosen=job.list[i],cell=el("div","a31-cell");
  cell.classList.toggle("next",pos===i);
  cell.classList.toggle("done",i<pos&&chosen!==null);
  cell.append(el("b","",keyName(k)),el("small","",i>=pos?"":chosen===null?"—":keyName(chosen)));
  grid.appendChild(cell);
 }
 const prev=button("previous","b small",()=>{
  job.list.pop();drawGuide(job);renewCapture(state)
 },"","previous");
 prev.disabled=!pos;
 const skip=button("skip","b small",()=>guideStep(job,null),"","skip");
 const done=button("finish","b c small",()=>stopLearn(true),"save","apply");
 done.disabled=!valid;
 box.append(grid,row(prev,skip,done,button("cancel","b small",()=>stopLearn(false),"","abort")));
 for(const cap of node("live").querySelectorAll(".a31-cap"))
  cap.classList.toggle("target",+cap.dataset.key===key);
}
function guideStep(job,k){
 if(k!==null){
  if(reserved(k)){status("conflict","warn");return true}
  if(job.list.includes(k)){status("already","warn");return true}
 }
 job.list.push(k);
 if(job.list.length===job.steps.length){stopLearn(true);return false}
 drawGuide(job);renewCapture(state);status("listening");
 return true;
}

function updateArcade(r){
 const mask=r.mapped;
 const x=r.virtualAxes||r.axes;
 const mx=((mask&32)?1:0)-((mask&128)?1:0)||(x[0]-128)/128||(x[2]-128)/128;
 const my=((mask&64)?1:0)-((mask&16)?1:0)||(x[1]-128)/128||(x[3]-128)/128;
 node("stickTop").style.transform="translate("+Math.round(mx*35)+"%,"+Math.round(my*35)+"%)";
 for(const cap of node("live").querySelectorAll("[data-key]"))
  cap.classList.toggle("on",!!(mask&(1<<+cap.dataset.key)));
 for(const b of node("live").querySelectorAll("[data-raw]"))
  b.classList.toggle("on",!!(r.raw&(1<<+b.dataset.raw)));
}
function updateLive(){
 if(!state||!state.last||!node("live"))return;
 const r=state.last;
 setText("testHint",t(r.test?"testHelp":"useTest"));
 if(state.area==="gyro")return updateMotion(r);
 if(state.hits!==r.hits){
  state.hits=r.hits;liveMark=performance.now()+900;
 }
 const hit=r.home||performance.now()<liveMark;
 const badge=node("badge");
 setText("badge",hit?t("triggered"):state.area==="arcade"?
  r.arcade?t("arcade"):r.usb?"USB":"Bluetooth":r.native?t("native"):t("active"));
 badge.dataset.ok=hit?"1":"0";
 setText("input",names(r.buttons,r.raw));
 setText("output",names(r.mapped));
 if(state.area==="arcade")updateArcade(r);
 else{
  const buttons=GPN.filter((k,i)=>r.buttons&GPB[i]);
  const [lx,ly,rx,ry,l2,r2]=r.axes;
  draw(state.drawing,{buttons,lx,ly,rx,ry,l2,r2});
  if(node("keys"))for(const [i,b] of node("keys").querySelectorAll(".a31-chip").entries())
   b.classList.toggle("hit",!dirty()&&(i<r.step||hit));
 }
}
async function learn(target){
 const me=state;
 if(!me||me.testPending||me.learn)return;
 const section=target==="home"?"home":"arcade";
 if(!await toggleTest(true)||!isLive(me)||me.area!==section)return;
 clearTimeout(timer);const ticket=++epoch;
 try{
  const r=OFF?preview.read():await api("GET","/api/perfil?slot="+me.slot+"&listen=1");
  if(!isLive(me)||ticket!==epoch||!afterRequest(r)||me.area!==section||document.hidden)return;
  if(!OFF&&!r.test){status("learnFail","warn");return}
  if(r.cal===1){status("busy","warn");return}
  me.learn={target,last:r.seq,old:me.cfg.keys.slice(),waiting:!!(r.buttons||r.raw)};
  if(target==="home"){me.cfg.keys=[];drawHome()}
  else if(target==="arrows"||target==="panel"){
   const job=me.learn;
   job.steps=target==="panel"?panelKeys:arrowKeys;
   job.list=[];
   node("remap").hidden=true;
   node("guide").hidden=false;
   node("stick").disabled=node("leverFrom").disabled=true;
   if(node("raw"))node("raw").setAttribute("inert","");
   drawGuide(job);
  }else{
   label(node("detect"),"cancel");node("detect").onclick=()=>stopLearn(false);
   setText("mapHint",t("listening"));
  }
  enable();
  status(me.learn.waiting?"testFirst":"listening");
  renewCapture(me);
 }catch(e){if(isLive(me))status("network","warn")}
 finally{if(isLive(me))queue(50)}
}
function stopLearn(commit){
 const me=state;
 if(!me||!me.learn)return;
 clearTimeout(homeTimer);
 const job=me.learn;me.learn=null;
 if(job.target==="home"){
  if(!commit)me.cfg.keys=job.old;
  drawHome();
 }else if(job.steps){
  if(commit){
   for(const [i,k] of job.list.entries()){
    if(k===null)continue;
    me.cfg.map[k]=k===job.steps[i]?0:job.steps[i]+1;
   }
   if(job.target==="arrows"&&job.list.some(k=>k!==null)){
    if(me.cfg.stick<2)me.cfg.stick=2;
    me.cfg.lever=1;
    node("stick").value=String(me.cfg.stick);node("leverFrom").value="1";
   }
  }
  node("remap").hidden=false;
  node("guide").hidden=true;
  node("guide").replaceChildren();
  node("stick").disabled=false;
  if(node("raw"))node("raw").removeAttribute("inert");
  stickText();choose(me.choice);
  for(const cap of node("live").querySelectorAll(".a31-cap"))cap.classList.remove("target");
 }else if(node("detect")){
  label(node("detect"),"detected");node("detect").onclick=()=>learn("arcade");
  setText("mapHint",t(me.last.available?"mapHint":"mapBase"));
 }
 change();
}
function readEdges(r){
 const job=state.learn;
 if(!job)return;
 if(!OFF&&!r.test){stopLearn(false);status("learnFail","warn");return}
 if(job.waiting){
  job.last=r.seq;
  if(!r.buttons&&!r.raw){job.waiting=false;status("listening");if(job.steps)drawGuide(job)}
  return;
 }
 if(r.seq-job.last>12){stopLearn(false);status("recordEnd","warn");return}
 for(const [seq,buttons,raw] of r.edges||[]){
  if(seq<=job.last)continue;
  job.last=seq;
  const btn=(buttons&65535)|((buttons&0x100000)?65536:0);
  const b=state.last.binds||[];
  const list=[];
  let covered=0;
  for(let i=0;i<32;i++){
   if(!(raw&(1<<i)))continue;
   list.push(17+i);
   const m=b[i]||0;
   covered|=(m&65535)|((m&0x100000)?65536:0);
  }
  const extra=raw?(btn&~covered):btn;
  for(let i=0;i<17;i++)if(extra&(1<<i))list.push(i);
  if(!list.length)continue;
  if(list.length>1&&(job.target!=="home"||state.cfg.home!==2)){
   status("multi","warn");continue
  }
  for(const k of list){
   if(job.steps){
    if(!guideStep(job,k))return;
    continue;
   }
   if(job.target==="arcade"){
    choose(k);stopLearn(true);return;
   }
   if(addStep(k))status("listening");
   if(state.cfg.keys.length===amax[state.cfg.home]){stopLearn(true);return}
  }
 }
}

/* O exportador inclui o leitor local apenas na cópia para file://. */
const preview=null; /* LOCAL_ONLY */
window.AP31={shortcuts,leave};
if(node("help"))node("help").textContent=t("help");
for(const {c} of cards.values())shortcuts(c,+c.dataset.p-1);
if(OFF){
 const demo=node("offline");
 demo.hidden=false;
 const inner=el("section","a31-welcome i-v");
 inner.append(title("local","gyro"),hint("demo"));
 const b=button("try","b p",()=>open(0,"gyro",b),"gyro","try");
 inner.appendChild(b);
 demo.appendChild(inner);
}
window.addEventListener("beforeunload",e=>{
 if(dirty()){e.preventDefault();e.returnValue=""}
});
})();
