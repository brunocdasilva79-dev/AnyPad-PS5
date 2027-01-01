/* SPDX-License-Identifier: GPL-3.0-or-later
 * Parte exclusiva de Teste-local.html. Nenhuma conexão de rede. O usuário
 * escolhe o periférico. Leia relatórios HID de controle, sem saída ou rumble.
 */
function localPreview(){
 const mod=new WebAssembly.Module(Uint8Array.from(atob("__WASM__"),c=>c.charCodeAt(0)));
 const x=new WebAssembly.Instance(mod).exports;
 const bytes=new Uint8Array(x.memory.buffer,x.input_buffer(),513);
 const view=new Int32Array(x.memory.buffer,x.output_buffer(),41);
 x.local_start();
 const m={ok:1,active:1,slot:0,players:1,sid:1,rev:1,usb:1,vid:0,pid:0,native:0,arcade:1,
   available:65535,test:1,seq:0,edges:[],buttons:0,raw:0,config:pack(newConfig())};
 let tilt=false,device=null,kind=0,source="example",pending=false,feature=false;
 let frame=0,release=0,attempt=0,pc=null,pcMap=false,lastTime=-1;
 let logical=0,physical=0;
 const time=()=>performance.now()*1000;
 const bit=n=>1<<(n===16?20:n);
 const range=(i,n)=>Array.from(view.subarray(i,i+n));

 function resetButtons(){
  clearTimeout(release);
  m.binds=Array.from({length:32},(_,i)=>i<16?bit(i):0);
  for(let i=0;i<32;++i)x.local_bind(i,m.binds[i]);
  logical=physical=0;
  pc=null;pcMap=false;
  m.native=0;m.arcade=1;m.available=65535;
  buttons(0,0);
 }
 function buttons(mask,hid,lx=128,ly=128,rx=128,ry=128,l2=0,r2=0){
  x.local_pad(mask,hid,m.arcade,lx,ly,rx,ry,l2,r2,time());
  x.local_read(time());
  const b=view[25]>>>0,h=view[26]>>>0;
  const down=(b&~m.buttons)>>>0,raw=(h&~m.raw)>>>0;
  m.buttons=b;m.raw=h;
  if(down||raw){
   m.edges.push([++m.seq,down,raw]);
   if(m.edges.length>12)m.edges.shift();
  }
 }
 function clickExample(k){
  clearTimeout(release);
  const chord=unpack(m.config).home===2;
  if(!chord){logical=physical=0;buttons(0,0)}
  if(k>=17)physical|=1<<(k-17);
  else logical|=bit(k);
  buttons(logical|(physical&65535),physical);
  release=setTimeout(()=>{logical=physical=0;buttons(0,0);queue(0)},chord?1250:240);
  queue(0);
 }
 function selectPad(g){
  resetButtons();
  if(!g)return;
  pc={index:g.index,id:g.id};
  pcMap=g.mapping==="standard";
  m.native=+(pcMap&&g.buttons.length>=17);
  m.arcade=+!pcMap;
  m.available=g.buttons.length>=32?4294967295:(2**g.buttons.length-1);
  m.binds=Array.from({length:32},(_,i)=>pcMap?(GPB[i]||0):0);
  for(let i=0;i<32;++i)x.local_bind(i,m.binds[i]);
 }
 function animate(){
  frame=0;
  if(!state||document.hidden||tab!=="perfil")return;
  const now=time();
  if(state.area==="gyro"&&source==="example"&&now!==lastTime){
   const angle=tilt?Math.sin(now/720000)*.52:0;
   x.local_example(tilt?Math.cos(now/720000)*41.38:0,Math.cos(angle),-Math.sin(angle),now);
   lastTime=now;
  }
  if(pc&&state.area!=="gyro"){
   const g=gpList().find(g=>g.index===pc.index&&g.id===pc.id);
   if(!g){
    stopLearn(false);
    resetButtons();status("missing","warn");
    if(node("pcPad"))node("pcPad").value="-1";
    if(node("exampleButtons"))node("exampleButtons").hidden=false;
   }else{
    const s=gpState(g);
    let raw=0;
    for(let i=0;i<g.buttons.length&&i<32;++i)if(g.buttons[i].pressed)raw|=1<<i;
    buttons(pcMap?s.b:0,raw,s.lx,s.ly,s.rx,s.ry,pcMap?s.l2:0,pcMap?s.r2:0);
   }
  }
  frame=requestAnimationFrame(animate);
 }
 function start(){
  if(!frame&&!document.hidden)animate();
 }

 function read(){
  start();
  x.local_read(time());
  if(view[19]!==m.rev){
   m.rev=view[19];
   const c=unpack(m.config);c.autoZero=view[24];m.config=pack(c);
  }
  Object.assign(m,{sensor:view[0],source:view[1],samples:view[2],cal:view[3],progress:view[4],
    autoReady:view[5],bias:range(6,3),gyro:range(9,3),accel:range(12,3),pose:range(15,4),
    mapped:view[20]>>>0,home:view[21],hits:view[22],step:view[23],axes:range(27,6),
    factory:view[35],virtualAxes:[view[33],view[34],view[39],view[40]]});
  if(node("unadjusted")){
   setText("unadjusted",m.sensor?t("rawRate")+" · "+range(36,3).map(v=>nf(v/1000,2)).join(" / ")+" °/s":"");
  }
  return {...m,edges:m.edges.slice()};
 }
 function post(op,c){
  if(op==="save"||op==="defaults"){
   const next=op==="defaults"?newConfig():c;
   const hex=pack(next);
   bytes.set(hex.match(/../g).map(v=>parseInt(v,16)));
   if(!x.local_config())return {ok:0,error:"config"};
   if(op==="defaults")x.local_action(3,time());
   m.config=hex;
   if(!pc){clearTimeout(release);logical=physical=0;buttons(0,0)}
  }else x.local_action({center:1,calibrate:2,zero:3}[op],time());
  return read();
 }

 // Evitar inferir o formato do movimento a partir de eixos de joystick.
 function protocol(d){
  const v=d.vendorId,p=d.productId;
  if(v===0x054c){
   if([0x0ce6,0x0df2].includes(p))return 2;
   if([0x05c4,0x09cc,0x0ba0].includes(p))return 1;
   if(p===0x0268)return 6;
  }
  if(v===0x057e){
   if(p===0x2007)return 7;
   if([0x2006,0x2009,0x200e].includes(p))return 3;
  }
  if(v===0x28de&&[0x1102,0x1142].includes(p))return 5;
  if(v===0x0c12&&p===0x0e20)return 1;
  return 0;
 }
 async function readFactory(d,type,usb){
  if(!d.receiveFeatureReport||d.vendorId!==0x054c||(type!==1&&type!==2))return;
  const id=type===1&&usb?2:5,expected=id===2?37:41;
  try{
   const data=await d.receiveFeatureReport(id);
   if(device!==d||kind!==type||!d.opened)return;
   const body=new Uint8Array(data.buffer,data.byteOffset,data.byteLength);
   if(body.length===expected-1){bytes[0]=id;bytes.set(body,1)}
   else if(body.length===expected&&body[0]===id)bytes.set(body);
   else return;
   x.local_factory(type,+usb,expected);
  }catch(e){/* Relatório de fábrica é opcional. */}
 }
 function input(e){
  if(device!==e.device||source!=="real"||document.hidden)return;
  const data=e.data,n=data.byteLength,id=e.reportId;
  if(!n||n>512)return;
  const at=id?1:0;
  bytes[0]=id;
  bytes.set(new Uint8Array(data.buffer,data.byteOffset,n),at);
  const usb=bytes[0]!==0x31&&bytes[0]!==0x11&&(bytes[0]!==1||n>=31);
  if(!feature){
   feature=true;
   readFactory(device,kind,usb);
  }
  // Um relatório Bluetooth básico 01 só tem botões. Nunca tratá-lo como USB.
  if(bytes[0]===1&&!usb)return;
  x.local_input(kind,+usb,n+at,time());
 }
 function setSource(){
  if(!node("readGyro"))return;
  const real=source!=="example";
  label(node("readGyro"),real?"leaveGyro":"readGyro");
  node("readGyro").disabled=pending;
  node("demoMotion").parentNode.hidden=real;
  node("demoMotion").checked=tilt;
  node("deviceHint").dataset.kind=source==="lost"?"warn":"";
  setText("deviceHint",source==="lost"?t("unavailable"):t("onlyRead"));
 }
 function releaseDevice(next){
  ++attempt;pending=false;
  const d=device;
  device=null;kind=0;feature=false;
  if(d){
   d.removeEventListener("inputreport",input);
   navigator.hid.removeEventListener("disconnect",unplug);
   if(d.opened)d.close().catch(()=>{});
  }
  if(source!==next||d){
   source=next;tilt=false;
   x.local_action(4,time());
   setSource();
  }
 }
 function unplug(e){
  if(e.device===device){releaseDevice("lost");queue(0)}
 }
 async function chooseDevice(){
  if(pending)return;
  if(source!=="example"){releaseDevice("example");queue(0);return}
  const job=++attempt;
  pending=true;setSource();
  try{
   const filters=[{usagePage:1,usage:4},{usagePage:1,usage:5},
    {vendorId:0x28de,productId:0x1102},{vendorId:0x28de,productId:0x1142}];
   const [d]=await navigator.hid.requestDevice({filters});
   if(!d||attempt!==job)return;
   await d.open();
   if(attempt!==job||document.hidden||!state||state.area!=="gyro"){
    await d.close();return;
   }
   device=d;kind=protocol(d);feature=false;source="real";tilt=false;
   x.local_action(4,time());
   d.addEventListener("inputreport",input);
   navigator.hid.addEventListener("disconnect",unplug);
  }catch(e){
   if(job===attempt&&e.name!=="NotFoundError")releaseDevice("lost");
  }finally{
   if(job===attempt){pending=false;setSource()}
   queue(0);
  }
 }

 function controls(parent,area){
  const box=el("div","a31-demo");
  if(area==="gyro"){
   box.appendChild(check("localTilt",tilt,on=>{tilt=on;queue(0)},"demoMotion"));
   if(navigator.hid&&navigator.hid.requestDevice){
    box.append(row(button("readGyro","b small c",chooseDevice,"gyro","readGyro")),
      hint("onlyRead","deviceHint"));
   }
   box.appendChild(hint("","unadjusted"));
  }else{
   const choose=select("button",inputs(65535),area==="arcade"?17:14,()=>{},"demoKey");
   const sample=row(choose,button("localButton","b small c",()=>clickExample(+choose.value),"","demoPress"));
   sample.id=id("exampleButtons");sample.hidden=!!pc;
   const list=gpList();
   if(list.length){
    const options=[[-1,t("example")],...list.map(g=>[g.index,gpName(g)])];
    const selectPc=select("realPad",options,pc?pc.index:-1,n=>{
     stopLearn(false);
     selectPad(gpList().find(g=>g.index===n));
     sample.hidden=!!pc;node("pcButtons").hidden=!pc;
     queue(0);
    },"pcPad");
    const tip=hint("pcButtons","pcButtons");
    tip.hidden=!pc;
    box.append(field("realPad",selectPc),tip);
   }
   box.appendChild(sample);
  }
  parent.appendChild(box);
  setSource();start();
 }
 function pause(){
  releaseDevice("example");
  cancelAnimationFrame(frame);frame=0;
  if(pc||release||logical||physical)resetButtons();
  if(node("pcPad"))node("pcPad").value="-1";
  if(node("exampleButtons"))node("exampleButtons").hidden=false;
  if(node("pcButtons"))node("pcButtons").hidden=true;
 }
 resetButtons();
 return {read,post,controls,pause,close:pause};
}
