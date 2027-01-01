/* Prévia básica para navegadores sem WebAssembly. */
function simplePreview(){
 const m={ok:1,active:1,slot:0,players:1,sid:1,rev:1,usb:1,vid:0,pid:0,native:0,arcade:1,hold:9,holdTaken:0,
  autoReady:0,factory:0,bias:[0,0,0],cal:0,progress:0,source:1,samples:0,gyro:[0,0,0],
  accel:[0,1000,0],pose:[0,0,0,10000],buttons:0,raw:0,available:65535,mapped:0,
  axes:[128,128,128,128,0,0],home:0,hits:0,step:0,test:1,seq:0,edges:[],
  binds:Array.from({length:32},(_,i)=>i<16?(1<<i):0),config:pack(newConfig())};
 let tilting=false,calTime=0,releaseTimer=0,last=0,hold=0,pressed=new Set();
 function read(){
  const now=performance.now(),cfg=unpack(m.config);
  m.sensor=+(cfg.mode!==1);
  m.source=cfg.mode===4?3:1;
  if(m.sensor){
   m.samples++;
   if(tilting){
    const a=Math.sin(now/720)*.52;
    m.gyro=[Math.round(Math.cos(now/720)*41380*cfg.gain/100)*(cfg.invert&1?-1:1),0,0];
    m.pose=[Math.round(Math.sin(a/2)*10000),0,0,Math.round(Math.cos(a/2)*10000)];
    m.accel=[0,Math.round(Math.cos(a)*1000),-Math.round(Math.sin(a)*1000)];
   }else{m.gyro=[0,0,0];m.pose=[0,0,0,10000];m.accel=[0,1000,0]}
  }
  if(m.cal===1){
   m.progress=Math.min(100,Math.round((now-calTime)/19));
   if(tilting)m.cal=3;
   else if(m.progress===100){m.cal=2;m.rev++;cfg.autoZero=0;m.bias=[14,-52,8];m.config=pack(cfg)}
  }
  if(!m.sensor){m.pose=[0,0,0,10000];m.gyro=m.accel=[0,0,0]}
  if(now-last>cfg.interval)m.step=0;
  m.home=+(now<hold);
  m.mapped=m.home?ps:0;
  for(const k of pressed){
   if(m.home&&cfg.keys.includes(k))continue;
   let v=cfg.map[k]?cfg.map[k]-1:k>=17?k-17:k;
   if(v<17)m.mapped|=1<<(v===16?20:v);
  }
  return {...m,edges:m.edges.slice()};
 }
 function activate(k){
  const cfg=unpack(m.config),now=performance.now();
  if(now-last>cfg.interval)m.step=0;
  last=now;
  clearTimeout(releaseTimer);
  if(cfg.home!==2)pressed.clear();
  pressed.add(k);
  let b=k<17?1<<(k===16?20:k):0,raw=k>=17?1<<(k-17):0;
  m.raw=0;m.buttons=0;
  for(const key of pressed){
   if(key>=17)m.raw|=1<<(key-17);
   else m.buttons|=1<<(key===16?20:key);
  }
  m.edges.push([++m.seq,b,raw]);m.edges=m.edges.slice(-12);
  if(cfg.home===3){
   let matched=0;
   for(let len=m.step+1;len>0;--len){
    if(cfg.keys[len-1]!==k)continue;
    let i=0;
    while(i<len-1&&cfg.keys[i]===cfg.keys[m.step+1-len+i])++i;
    if(i===len-1){matched=len;break;}
   }
   m.step=matched;
  }
  if(cfg.home===1&&cfg.keys[0]===k||cfg.home===2&&cfg.keys.every(key=>pressed.has(key))||
      cfg.home===3&&m.step===cfg.keys.length){
   ++m.hits;m.step=0;hold=now+(cfg.long?1500:120);
  }
  releaseTimer=setTimeout(()=>{m.raw=m.buttons=0;pressed.clear()},cfg.home===2?800:250);
  queue(0);
 }
 function controls(parent,area){
  const box=el("div","a31-demo");
  box.appendChild(hint("demo"));
  if(area==="gyro"){
   box.appendChild(check("localTilt",tilting,on=>{tilting=on;queue(0)},"demoMotion"));
  }else{
   const source=select("button",inputs(m.available),area==="arcade"?17:14,()=>{},"demoKey");
   box.appendChild(row(source,button("localButton","b small c",()=>activate(+source.value),"","demoPress")));
  }
  parent.appendChild(box);
 }
 function post(op,c){
  if(op==="save"||op==="defaults"){
   const reset=op==="defaults"||c.autoZero||unpack(m.config).mode!==c.mode;
   m.config=pack(op==="save"?c:newConfig());
   if(reset)m.bias=[0,0,0];
   m.rev++;m.cal=0;m.step=0;hold=0;pressed.clear();m.buttons=m.raw=0;
  }
  if(op==="calibrate"){m.cal=1;calTime=performance.now()}
  if(op==="center")tilting=false;
  if(op==="zero"){m.bias=[0,0,0];m.rev++;m.cal=0}
  return read();
 }
 return {read,post,controls};
}
