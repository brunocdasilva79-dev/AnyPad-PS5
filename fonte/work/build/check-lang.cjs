/* Every language in a browser, with a simulated AnyPad: PS5 window and phone, every tab.
 * Fails on a page error, a Portuguese text left over, something wider than the window, a label
 * that is cut. usage: node build/check-lang.cjs [outdir for photos] [code ...] */
const http=require("http"),fs=require("fs"),path=require("path"),{chromium}=require("playwright");
const page=fs.readFileSync("build/web.bin"),out=process.argv[2],only=process.argv.slice(3);
const PS5="Mozilla/5.0 (PlayStation; PlayStation 5/13.60) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.0 Safari/605.1.15";
const base=[];for(const l of fs.readFileSync("src/lang/pt-BR.txt","utf8").split("\n"))if(/^\d+\|/.test(l))base.push(l.slice(l.indexOf("|")+1));
const key=s=>{let h=5381;for(let i=0;i<s.length;i++)h=Math.imul(h^s.charCodeAt(i),16777619);return((h>>>0)%1679616).toString(36)};   /* as L() */
const texts=c=>c==="pt-BR"?{}:new Function(fs.readFileSync("build/lang/"+c+".js","utf8").replace("APL=","var APL=")+";return APL")();
const codes=fs.readFileSync("build/lang/lang.h","utf8").match(/"[\w-]+"/g).map(x=>x.slice(1,-1)).filter(c=>!only.length||only.includes(c));
if(out)fs.mkdirSync(out,{recursive:true});
const SIZES=(process.env.SIZES||"1540x700,390x844").split(",").map(x=>x.split("x").map(Number));   /* windows, e.g. SIZES=820x1180,320x568 */
const sleep=ms=>new Promise(r=>setTimeout(r,ms));
function server(posted){
 const ds4={slot:1,addr:"AA:BB:CC:00:00:01",profile:"DualShock 4",vid:"054c",pid:"09cc",lx:96,ly:110,rx:150,ry:120,l2:0,r2:140,buttons:["cross","r1"],battery:70,charging:true},
  gen={slot:2,addr:"AA:BB:CC:00:00:02",profile:"8BitDo Pro 2",vid:"2dc8",pid:"6006",lx:128,ly:128,rx:128,ry:128,l2:0,r2:0,buttons:[],battery:45},
  state={version:"v2",running:true,bluetooth:"ok",pairing:0,pads:[ds4,gen],paired:[{...ds4,le:false,connected:true},{...gen,le:false,connected:true},{addr:"AA:BB:CC:00:00:03",profile:"Xbox",vid:"045e",pid:"0b13",le:true,connected:false}]},
  bt={shared:1,windows:0,guard:1,btyield:0,pending:0,stopping:0,listen:0,func:0,nfunc:2,pauses:1,left:0,auto:0,sys_ev:0,sys_acl:4,own_ev:17,own_acl:20138};
 let seq=0,test=0;const m={bt,state,log:"[ 1] linha\n",ov:{on:0,pos:7,size:1,op:100,run:0,ov:null}};
 const srv=http.createServer((q,r)=>{
  if(q.url==="/")return q.socket.end(page);
  if(q.url.startsWith("/idiomas/")){r.writeHead(200,{"Content-Type":"text/javascript; charset=utf-8"});return r.end(fs.readFileSync("build/lang"+q.url.slice(8)))}
  if(q.url.startsWith("/visual/")&&fs.existsSync("src"+q.url)){r.writeHead(200,{"Content-Type":q.url.endsWith("jpg")?"image/jpeg":q.url.endsWith("webp")?"image/webp":"font/woff"});return r.end(fs.readFileSync("src"+q.url))}
  const w=q.url.split("?")[0].split("/").at(-1);
  if(q.method==="POST")posted.push(q.url);
  if(w==="testmode")test=q.url.endsWith("on=0")?0:1;
  if(w==="log"){r.writeHead(200,{"Content-Type":"text/plain; charset=utf-8"});return r.end(m.log)}
  const ans={state,btsys:bt,send:{send:4},sticks:{st:[4,0,100,6,0,100]},bind:{mode:"auto"},touchpad:{tp:2},btfunc:{btfunc:2},btlink:{btlink:2},ds4rate:{ds4:1},overlay:m.ov,testmode:{on:test,left:100},
   precision:{seq:++seq,s:[128,126,140+seq%60,120,0,120],b:0,bs:0,sm:4,live:1,st:[4,0,100,6,0,100],ns:150,da:417,dm:3000,ca:80,cm:390,bp:12,rp:3,bm:4,lk:0,hz:250,iavg:4010,imin:3120,imax:5690}};
  r.writeHead(200,{"Content-Type":"application/json"});r.end(JSON.stringify(ans[w]||{ok:1}))});
 return new Promise(res=>srv.listen(0,"127.0.0.1",()=>res({srv,m})));
}
/* in the page: texts still in Portuguese, things cut or outside */
function look(left){
 const bad=[],W=innerWidth,vis=e=>{const r=e.getBoundingClientRect();return r.width>0&&r.height>0&&getComputedStyle(e).visibility!=="hidden"};
 if(document.documentElement.scrollWidth>W+1)bad.push("page wider than the window: "+document.documentElement.scrollWidth);
 const w=document.createTreeWalker(document.body,NodeFilter.SHOW_TEXT);let n;
 while((n=w.nextNode())){
  const p=n.parentElement,t=n.data.trim();if(!t||/^(SCRIPT|STYLE)$/.test(p.tagName))continue;
  for(const x of t.split(" · "))if(left.includes(x))bad.push("Portuguese: "+x);
  if(!vis(p)||p.closest("option,select,svg"))continue;
  const g=document.createRange();g.selectNodeContents(n);
  for(const r of g.getClientRects())if(r.width&&(r.left<-1||r.right>W+1)){let q=p,h=false;while(q){const s=getComputedStyle(q);if(/auto|scroll|hidden/.test(s.overflowX)&&q.clientWidth<W)h=true;q=q.parentElement}if(!h)bad.push("outside the window: "+t.slice(0,50));break}
 }
 for(const e of document.body.querySelectorAll("*"))if(vis(e)&&!e.closest("svg,select")&&!/^(TEXTAREA|PRE|INPUT|CANVAS)$/.test(e.tagName)){
  const s=getComputedStyle(e),name="<"+e.tagName.toLowerCase()+(e.id?"#"+e.id:"")+"> ";if(!/hidden|clip/.test(s.overflowX)||e.matches("html,body"))continue;
  const box=e.getBoundingClientRect(),tw=document.createTreeWalker(e,NodeFilter.SHOW_TEXT);let q;
  while((q=tw.nextNode()))if(q.data.trim()&&vis(q.parentElement)&&!q.parentElement.closest("svg,select")){const g=document.createRange();g.selectNodeContents(q);
   for(const r of g.getClientRects())if(r.width>1&&(r.left<box.left-1||r.right>box.right+1)){bad.push("cut: "+name+q.data.trim().slice(0,60));break}}
 }
 /* a label that comes out of its button */
 for(const e of document.body.querySelectorAll("button,.badge"))if(vis(e)&&e.scrollWidth>e.clientWidth+1&&e.clientWidth)bad.push("wider than its button: "+e.textContent.trim().slice(0,60));
 /* a tab, a badge or a value is one line; a button at most two */
 for(const e of document.body.querySelectorAll("nav button,.badge,button,.seg button"))if(vis(e)&&e.textContent.trim()){
  const tw=document.createTreeWalker(e,NodeFilter.SHOW_TEXT),max=e.matches("nav *,.badge")?1:2;let q;
  while((q=tw.nextNode()))if(q.data.trim()){const ys=[],g=document.createRange();g.selectNodeContents(q);for(const r of g.getClientRects())if(r.width>1&&!ys.some(y=>Math.abs(y-r.top)<r.height*.6))ys.push(r.top);
   if(ys.length>max)bad.push(ys.length+" lines: "+q.data.trim().slice(0,60))}
 }
 for(const e of document.body.querySelectorAll("[aria-label]"))if(left.includes(e.getAttribute("aria-label")))bad.push("Portuguese aria-label: "+e.getAttribute("aria-label"));
 return [...new Set(bad)];
}
async function one(b,code,size){
 const posted=[],errs=[],found=[],{srv,m}=await server(posted),phone=size[0]<800;
 const own=texts(code),all=new Set(Object.values(own)),left=base.filter(t=>own[key(t)]&&!all.has(t));   /* what the language says in another way */
 const ctx=await b.newContext({viewport:{width:size[0],height:size[1]},locale:code==="no"?"nb-NO":code,...(phone?{isMobile:true,hasTouch:true}:{userAgent:PS5})}),pg=await ctx.newPage();
 pg.setDefaultTimeout(8000);pg.on("pageerror",e=>errs.push(e.message));pg.on("console",x=>{if(x.type()==="error")errs.push(x.text())});
 try{
  await pg.goto("http://127.0.0.1:"+srv.address().port+"/");await sleep(500);
  const got=await pg.evaluate(()=>[LANG,document.documentElement.lang,document.documentElement.dir]);
  if(got[0]!==code||got[1]!==code||got[2]!==(code==="ar"?"rtl":""))found.push("language "+got);
  const see=async tag=>{for(const x of await pg.evaluate(look,left))if(!found.some(f=>f.endsWith(x)))found.push(tag+": "+x);
   if(out)await pg.screenshot({path:path.join(out,code+"-"+size[0]+"-"+tag+".png"),fullPage:phone})};
  const tab=async t=>{await pg.click("nav button[data-t="+t+"]");await sleep(phone?500:350)};
  await see("pads");await pg.click("#tstart");await sleep(400);await see("test");await pg.click("#tstop");await sleep(300);
  await tab("prec");await sleep(500);await see("prec");
  await tab("ov");await see("ov");
  for(const [i,x] of [{on:1,run:2},{run:4},{run:5},{run:9,ov:{st:1,why:0}},{ov:{st:2,why:0}},{ov:{st:3,why:0}},{ov:{st:4,why:0}},{on:0,run:0,ov:{st:5,why:1}},{ov:{st:5,why:2}},{ov:{st:5,why:4}}].entries()){
   const was=await pg.textContent("#ovst");Object.assign(m.ov,x);await sleep(1150);await see("ov"+i);if(was===await pg.textContent("#ovst")&&i!==2)found.push("overlay: the same line for state "+i)}
  await tab("conn");await see("conn");
  for(const w of [{why:4,left:2,total:2},{why:5,left:9,total:10,seen:0},{why:6,left:28,total:30},{why:3,left:30,total:30},{why:6,left:8,total:10,seen:1}]){Object.assign(m.bt,{guard:3,windows:m.bt.windows+1,seen:0},w);await sleep(1150);await see("window"+w.why+(w.seen?"s":""))}
  Object.assign(m.bt,{guard:2,left:0,why:0,seen:0});m.state.pads=[];await sleep(1150);await see("idle");
  Object.assign(m.bt,{guard:0,listen:20});await sleep(1150);await see("listen");
  m.state.pairing=42;await sleep(1150);await see("pairing");m.state.pairing=0;
  m.state.running=false;m.state.bluetooth="failed";
  for(const[i,x]of["No se pueden crear mandos virtuales en este sistema (ver el log). No se ha tocado el Bluetooth.","El chip Bluetooth no responde (4 intentos, con y sin credenciales elevadas).","Se perdio el Bluetooth (sin respuesta del chip). Pulsa Reintentar."].entries()){
   m.state.reason=x;await sleep(1150);await see("failed"+i);const t=await pg.textContent("#btreason");if(!t||t===x||!await pg.isVisible("#btreason"))found.push("the reason is not translated: "+t)}
  await tab("pads");await see("nopads");await tab("prec");await see("prec0");
  await tab("sys");await pg.click("#dgmake");await sleep(700);await see("sys");
  if(!phone){await sleep(1200);if(!posted.includes("/api/lang?v="+code))found.push("the PS5's page did not tell its language: "+posted.filter(x=>/lang/.test(x)))}
  else if(posted.some(x=>/api\/lang/.test(x)))found.push("a phone changed the PS5's language by itself");
 }catch(e){found.push("check stopped: "+e.message.split("\n")[0])}
 finally{await ctx.close();srv.close()}
 for(const e of errs)found.push("error: "+e);
 return found;
}
(async()=>{
 const exe=process.env.CHROMIUM||(fs.existsSync("/usr/bin/chromium")?"/usr/bin/chromium":undefined),b=await chromium.launch({...(exe?{executablePath:exe}:{}),args:["--no-sandbox"]});
 const jobs=[];for(const c of codes)for(const s of SIZES)jobs.push([c,s]);
 let bad=0;const run=async()=>{for(let j;(j=jobs.shift());){const f=await one(b,...j);if(f.length){bad+=f.length;console.log(j[0]+" "+j[1].join("x")+"\n  "+f.join("\n  "))}}};
 try{await Promise.all([run(),run(),run(),run()])}finally{await b.close()}
 console.log(codes.length+" languages, "+SIZES.length+" windows: "+(bad?bad+" problems":"all right"));process.exitCode=bad?1:0;
})();
