/* Exercise the exact scripts extracted from the build without a network, browser
 * or controller. The fixture only models DOM operations used by the app.
 * It checks state transitions and timers, not browser layout or device timings. */
const fs=require("node:fs"),vm=require("node:vm"),z=require("node:zlib"),a=require("node:assert/strict");
const bytes=fs.readFileSync("build/web.bin");
const html=z.gunzipSync(bytes.subarray(bytes.indexOf("\r\n\r\n")+4)).toString("utf8");
const code=Array.from(html.matchAll(/<script>([\s\S]*?)<\/script>/gi),x=>x[1]);
class N{
 constructor(tag){
   this.tag=tag;this.children=[];this.attrs={};this.dataset={};this.className=this.id=this.value="";
   this.style={setProperty(k,v){this[k]=v}};this.hidden=this.disabled=false;this.offsetWidth=100;this.offsetLeft=5;
   const classes=()=>this.className.split(/\s+/).filter(Boolean);
   this.classList={contains:x=>classes().includes(x),add:x=>{if(!this.classList.contains(x))this.className=classes().concat(x).join(" ")},
     remove:x=>{this.className=classes().filter(c=>c!==x).join(" ")},toggle:(x,b)=>{if(b)this.classList.add(x);else this.classList.remove(x)}};
 }
 setAttribute(k,v){this.attrs[k]=String(v);if(k.startsWith("data-"))this.dataset[k.slice(5)]=String(v);if(k==="class")this.className=String(v);if(/^(id|min|max|value)$/.test(k))this[k]=String(v);if(/^hidden|disabled$/.test(k))this[k]=true}
 getAttribute(k){return this.attrs[k]||null}
 removeAttribute(k){delete this.attrs[k]}
 get options(){return this.children.filter(n=>n.tag==="option")}
 get firstChild(){return this.children[0]}
 get lastChild(){return this.children.at(-1)}
 get textContent(){return this.children.map(n=>n.textContent??n).join("")}
 set textContent(s){this.children=s?[String(s)]:[]}
 set innerHTML(s){this.replaceChildren();parse(this,s)}
 append(...ns){ns.forEach(n=>this.appendChild(n))}
 appendChild(n){
   if(typeof n==="object"){
     if(n.parentNode)n.parentNode.children=n.parentNode.children.filter(e=>e!==n);
     n.parentNode=this;
     if(this.tag==="select"&&this.options.length===0)this.value=n.value;
   }
   this.children.push(n);return n
 }
 insertBefore(n,ref){this.appendChild(n);this.children.pop();const i=this.children.indexOf(ref);a(i>=0,"insertBefore: not a child");this.children.splice(i,0,n);return n}
 replaceChildren(...ns){this.children=[];if(this.tag==="select")this.value="";this.append(...ns)}
 insertCell(){return this.appendChild(new N("td"))}
 insertRow(){return this.appendChild(new N("tr"))}
 matches(q){
   if(q[0]==="#")return this.id===q.slice(1);
   if(q[0]===".")return this.classList.contains(q.slice(1));
   if(q[0]==="["){const [,k,v]=q.match(/^\[([\w-]+)(?:="([^"]+)")?\]$/);return k in this.attrs&&(!v||this.attrs[k]===v)}
   if(q==="button.on")return this.tag==="button"&&this.classList.contains("on");
   return q===this.tag
 }
 querySelectorAll(q){const out=[];for(const n of this.children)if(n instanceof N){if(n.matches(q))out.push(n);out.push(...n.querySelectorAll(q))}return out}
 querySelector(q){return this.querySelectorAll(q)[0]}
 getContext(){if(!this.cv){const calls=[],canvas=this;this.draws=calls;this.cv=new Proxy({},{get(t,k){if(k==="canvas")return canvas;return (...v)=>{a(k==="setLineDash"||(k==="drawImage"?v[0] instanceof N&&v.slice(1):v).every(Number.isFinite),k);calls.push(k)}}})}return this.cv}
}
function parse(root,s){
 const stack=[root];
 for(const item of s.replace(/<!--[\s\S]*?-->/g,'').matchAll(/<\/?[\w:-]+\b[^>]*>|[^<]+/g)){
   const p=stack.at(-1),text=item[0];
   if(text.startsWith("</")){a.equal(stack.pop().tag,text.slice(2,-1));continue}
   if(!text.startsWith("<")){if(text.trim())p.append(text);continue}
   const tag=text.match(/^<([\w:-]+)/)[1],node=p.appendChild(new N(tag));
   for(const m of text.matchAll(/\s([\w:-]+)(?:="([^"]*)")?/g))node.setAttribute(m[1],m[2]||"");
   if(tag==="canvas")node.width=+node.attrs.width;
   if(!text.endsWith("/>")&&!["input","meta","hr","br"].includes(tag))stack.push(node)
 }
 a.equal(stack.length,1);
}
async function run(offline){
 const D=new N("document"),events={},ID={},db={},tasks=new Map(),calls=[],gp=[];
 const on=(k,f)=>(events[k]??=[]).push(f), fire=k=>(events[k]||[]).forEach(f=>f());
 D.documentElement=D.appendChild(new N("html"));D.body=D.documentElement.appendChild(new N("body"));
 D.documentElement.appendChild(new N("meta")).setAttribute("id","tcol");
 parse(D.body,html.slice(html.indexOf("<body>")+6,html.indexOf("</main>")+7));
 for(const n of D.querySelectorAll("[id]")){a(!ID[n.id],n.id);ID[n.id]=n}
 D.write=s=>{throw Error("written: "+s)};D.getElementById=id=>{a(ID[id],"missing "+id);return ID[id]};D.createElement=t=>new N(t);D.addEventListener=on;
 const pad={slot:1,addr:"11:22:33:44:55:66",profile:"PS4",vid:"054c",pid:"09cc",lx:128,ly:128,rx:128,ry:128,l2:0,r2:0,buttons:[],battery:52};
 const state={version:"1.0.0",running:true,bluetooth:"ok",pairing:0,pads:[pad],paired:[{...pad,connected:true}]};
 const bt={shared:1,windows:1,guard:1,btyield:0,pending:0,stopping:0,listen:0};
 const ov={on:0,pos:7,size:1,op:100,run:0,ov:null};let holdSave=false,releaseSave;
 let m=0,st=[4,0,100,0,0,100],seq=0,clock=5000,tid=0,suspend=false,release;
 let failMode=false;
 const timeout=(fn,ms)=>{tasks.set(++tid,{fn,ms});return tid};
 const send=async(path,opts)=>{
   calls.push(path);a.equal(opts.headers["X-AnyPad"],"1");
   const route=path.slice(5).split("?")[0],val=path.split("?v=")[1];
   if(route==="send"&&val!==undefined){if(failMode)throw Error("dropped request");m=+val}
   if(route==="sticks"&&val!==undefined)st=val.split(",").map(Number);
   if(route==="overlay"&&opts.method==="POST"){
     if(failMode)throw Error("dropped request");
     const q=/^\/api\/overlay\?on=([01])&pos=([0-7])&size=([0-2])&op=(\d+)$/.exec(path);a(q,path);        /* as AnyPad reads it */
     Object.assign(ov,{on:+q[1],pos:+q[2],size:+q[3],op:+q[4]});ov.run=ov.on?ov.run||1:0;
     if(holdSave)await new Promise(r=>{releaseSave=r});
   }
   const answers={state,btsys:bt,send:{send:m},sticks:{st},bind:{mode:"auto"},touchpad:{tp:0},btfunc:{btfunc:2},btlink:{btlink:0},ds4rate:{ds4:0},overlay:ov,
     testmode:{on:!path.endsWith("on=0")},precision:{seq:++seq,s:[128,128,130,127,0,195],b:0,bs:0,sm:m,live:1,st,ns:150,da:m?417:2533,dm:3000,ca:80,cm:390,bp:0,rp:0,bm:0,lk:0,hz:165,iavg:6060,imin:4120,imax:11690}};
   if(route==="precision"&&suspend)await new Promise(r=>{release=r});
   return {ok:true,json:async()=>JSON.parse(JSON.stringify(answers[route]||{})),text:async()=>"sample log"}
 };
 const sandbox={console,innerWidth:1540,innerHeight:700,navigator:{userAgent:"PlayStation 5",languages:["pt-BR"],getGamepads:()=>gp},location:{protocol:offline?"file:":"http:",host:"local"},
 document:D,Element:N,Option:function(text,value){const node=new N("option");node.textContent=text;node.value=value;return node},
 localStorage:{setItem(k,v){db[k]=v},getItem:k=>db[k],removeItem(k){delete db[k]}},screen:{width:1540,height:700},
 performance:{now:()=>clock},AbortController,confirm:()=>true,scrollTo(){},fetch:send,addEventListener:on,
 setInterval(){},setTimeout:timeout,requestAnimationFrame:f=>timeout(f,16),clearTimeout:k=>tasks.delete(k),getComputedStyle:()=>({getPropertyValue:()=>"#fff"})};
 sandbox.window=sandbox;
 const ctx=vm.createContext(sandbox),exe=js=>vm.runInContext(js,ctx),settle=async()=>{await new Promise(r=>setImmediate(r))};
 const runTask=async id=>{const t=tasks.get(id);a(t,"missing timer "+id);tasks.delete(id);clock+=t.ms;await t.fn();await settle()};
 code.forEach(exe);await settle();
 a.equal(exe("DG.ev.filter(e=>e.k.startsWith('erro:')).length"),0);
 a.equal(ID.status.lastChild.textContent,offline?"Offline":"Em execução");
 if(offline){
  a.equal(calls.length,0);a(ID.gpads.firstChild.classList.contains("noDevice"));
  gp.push({index:0,id:"USB Pad",mapping:"standard",axes:[0,0,0,1],buttons:[{value:1,pressed:true}],timestamp:2});
  exe('scheduleGamepads()');a.equal(ID.pslot.value,"g0");a(ID.tstart.disabled);
  a.equal(exe("gcards.size"),1);a.equal(exe("[...gcards.values()][0].reading.textContent"),"✕");
  exe('show("prec")');await settle();a.equal(exe("P.gi"),0);a.equal(calls.length,0);
  exe('show("pads")');gp.pop();exe("scheduleGamepads()");a.equal(exe("gcards.size"),0);a(ID.gpads.firstChild.classList.contains("noDevice"));
  return;
 }
 a.equal(ID.pslot.value,"0");a(!ID.tstart.disabled);a.equal(ID.ver.textContent,"Versão 1.0.0");
 a(!calls.includes("/api/bind"));a(!calls.includes("/api/sticks"));
 const card=ID.pads.firstChild;a(card);a.equal(exe("cards.size"),1);
 for(let i=0;i<25;i++){clock+=150;await ctx.refresh()}
 a.equal(card,ID.pads.firstChild);a.equal(ctx.refreshDelay(),140);a.equal(ID.paired.children.length,1);
 pad.buttons=["cross","l1"];pad.rx=170;await ctx.refresh();a.equal(ctx.refreshDelay(),48);a.equal(exe("[...cards.values()][0].reading.textContent"),"✕ + L1");
 a.equal(exe("[...cards.values()][0].d.keys.r3.style.transform"),"translate(7.2%,0.0%)");
 a(exe("[...cards.values()][0].d.keys.cross").classList.contains("on"));a(!exe("[...cards.values()][0].d.keys.square").classList.contains("on"));
 await ID.tstart.onclick();a.equal(exe("TM.on"),1);a.equal(ctx.refreshDelay(),48);await ID.tstop.onclick();a.equal(exe("TM.on"),0);
 ctx.show("prec");await settle();a.equal(ID.testbar.parentNode.id,"precisionTest");a.equal(ID.modes.children[0].getAttribute("aria-pressed"),"true");
 a.equal(exe("P.st[0]"),4);clock+=2500;await runTask(exe("precTimer"));
 a(!ID.aimLegend.hidden);
 a.equal(ID.rawRight.textContent,"1,7%");a.equal(ID.outRight.textContent,"1,7%");
 a.equal(exe('aimEstimate(160,128,[0,0,100,0,0,100],5).join()'),"154,128");
 a.equal(exe('aimEstimate(96,128,[0,0,100,0,0,100],5).join()'),"102,128");
 a.equal(exe('aimEstimate(255,128,[0,0,100,0,0,100],5).join()'),"255,128");
 a.equal(exe('aimEstimate(130,127,[0,0,100,2,0,100],5).join()'),"128,128");
 a.equal(ID.delayNow.textContent,"2,53 ms");a(!ID.pin.disabled);ID.pin.onclick();a.equal(ID.delayRef.textContent,"2,53 ms");
 await ID.modes.children[2].onclick();a.equal(m,5);a.equal(ID.send.value,"5");a(ID.pin.disabled);
 clock+=2500;await runTask(exe("precTimer"));a.equal(ID.delayNow.textContent,"0,42 ms");a.equal(ID.delayRef.textContent,"2,53 ms");
 await ID.modes.children[1].onclick();a.equal(m,4);
 failMode=true;await ID.modes.children[0].onclick();a.equal(m,4);a.equal(ID.send.value,"4");a(ID.modeHint.textContent.includes("Não foi possível"));failMode=false;
 await ID.modes.children[0].onclick();a.equal(m,0);
 a.equal(exe("P.R.pts.length"),800);exe("for(let i=0;i<5000;i++)addStick(P.R,i%256,139)");a.equal(exe("P.R.size"),800);a.equal(exe("P.R.pts[(P.R.next+798)%800]"),4999%256);
 exe("for(let i=0;i<450;i++)addStick(P.R,128,128);drawAll()");const count=ID.cvr.draws.length;exe("addStick(P.R,128,128);drawAll()");a.equal(ID.cvr.draws.length,count);
 exe("{const S=P.R;for(let i=0;i<30;i++)addStick(S,40+i,90);drawAll()}");
 {const t=ID.cvr.sheets.trail.canvas.draws,b=ID.cvr.sheets.still.canvas.draws,nt=t.length,nb=b.length;exe("addStick(P.R,71,90);drawAll()");
  a.deepEqual(t.slice(nt),["beginPath","rect","fill"]);a.equal(b.length,nb);
  exe("for(let i=0;i<600;i++)addStick(P.R,100+i%20,90);drawAll()");a.equal(t[t.length-1],"fill");a(t.lastIndexOf("clearRect")>=nt+3);a(t.slice(t.lastIndexOf("clearRect")).filter(x=>x==="rect").length<=400)}
 exe("P.tt=performance.now()-700;P.rt=performance.now();P.R.dirty=true;$('rawRight').textContent='velho';drawAll()");a.notEqual(ID.rawRight.textContent,"velho");
 exe("P.tt=performance.now()-300;P.rt=performance.now();P.R.dirty=true;$('rawRight').textContent='velho';drawAll()");a.equal(ID.rawRight.textContent,"velho");
 exe("P.act=performance.now()-5000;P.run=0");await runTask(exe("precTimer"));a.equal(tasks.get(exe("precTimer")).ms,140);
 exe("P.act=performance.now()");await runTask(exe("precTimer"));a.equal(tasks.get(exe("precTimer")).ms,70);
 ID.tcenter.onclick();for(let i=0;i<9;i++)await runTask(exe("precTimer"));await runTask(exe("P.centerTimer"));a(!ID.aimCenter.disabled);
 ID.aimCenter.onclick();await settle();a.deepEqual(st,[4,0,100,2,0,100]);clock+=300;await runTask(exe("precTimer"));await runTask(exe("precTimer"));a.equal(ID.outRight.textContent,"0%");
 ID.tcenter.onclick();const old=exe("P.centerTimer");ctx.show("conn");await settle();a(!tasks.has(old));a.equal(ID.protect.parentNode.id,"connProtect");a(!ID.tcenter.disabled);
 a(calls.includes("/api/bind"));a.equal(ID.bind.value,"auto");a.equal(ID.btf.value,"1");
 suspend=true;ctx.show("prec");await settle();a(exe("precBusy"));ctx.show("sys");ctx.show("prec");await settle();suspend=false;release();await settle();
 a(!exe("precBusy"));a.equal([...tasks.values()].filter(t=>t.fn.name==="precTick").length,1);
 D.hidden=true;fire("visibilitychange");await settle();a.equal([...tasks.values()].filter(t=>/^(precTick|loop|gpLoop|gpSample)$/.test(t.fn.name)).length,0);
 D.hidden=false;fire("visibilitychange");await settle();a.equal([...tasks.values()].filter(t=>t.fn.name==="precTick").length,1);
 /* overlay: only its own tab asks for it, and it is sent whole */
 {const own=()=>calls.filter(c=>c.startsWith("/api/overlay")),posts=()=>own().filter(c=>c.includes("?")),timer=()=>exe("ovState.timer"),line=()=>ID.ovst.textContent;
  const press=(box,v)=>{const b=box.children.find(n=>n.tag==="button"&&n.dataset.v===String(v));a(b,"no button "+v);return box.onclick({target:{closest:()=>b}})};
  a.equal(own().length,0);a(ID.ovon.disabled);
  ctx.show("ov");await settle();a.deepEqual(own(),["/api/overlay"]);a(!ID.ovon.disabled);a.equal(ID.ovon.attrs["aria-checked"],"false");a(line().startsWith("Ligue para ver"));
  a.equal(tasks.get(timer()).ms,1000);await runTask(timer());a.equal(own().length,2);
  /* the preview: the first controller, live */
  await ctx.refresh();a(exe("ovDraw.keys.cross").classList.contains("on"));a.equal(exe("ovDraw.keys.r3.style.transform"),"translate(7.2%,0.0%)");a.equal(ctx.refreshDelay(),48);
  pad.buttons=[];pad.rx=128;await ctx.refresh();a(!exe("ovDraw.keys.cross").classList.contains("on"));clock+=9000;await ctx.refresh();a.equal(ctx.refreshDelay(),140);
  /* on */
  await ID.ovon.onclick();await settle();a.deepEqual(posts(),["/api/overlay?on=1&pos=7&size=1&op=100"]);a.equal(ID.ovon.attrs["aria-checked"],"true");a.equal(line(),"Ligando…");
  for(const [run,o,text,cls] of [[2,null,"Ligando…",""],[4,null,"Nenhum carregador de payload respondeu.","bad"],[5,null,"O overlay não abriu.","bad"],[0,null,"O overlay não abriu.","bad"],[9,null,"Aguardando resposta do overlay…",""],
    [9,{st:1},"Aguardando o jogo ser detectado.",""],[9,{st:2},"Entrando no jogo…",""],[9,{st:3},"Aparecendo no jogo.","live"],[9,{st:4},"Escondido.",""]]){
    Object.assign(ov,{run,ov:o&&{pid:9,why:0,src:0,...o}});await runTask(timer());a(line().startsWith(text),line());a.equal(ID.ovst.className,"hint "+cls)}
  /* where: the same places and sizes as the program's (overlay/src/desenho.cpp) */
  const cpp=fs.readFileSync("../overlay/src/desenho.cpp","utf8"),W=/kWidth\[3\] = \{(\d+), (\d+), (\d+)\}/.exec(cpp).slice(1).map(Number),[,side,end]=/kSideMargin = (\d+), kEndMargin = (\d+)/.exec(cpp).map(Number);
  for(let size=0;size<3;size++){if(size!==ov.size)await press(ID.ovsize,size);
   for(let pos=0;pos<8;pos++){
    if(pos!==ov.pos)await press(ID.ovpos,pos);await settle();a.equal(ov.pos,pos);a.equal(ov.size,size);
    a.deepEqual(ID.ovpos.children.filter(n=>n.attrs["aria-pressed"]==="true").map(n=>n.dataset.v),[String(pos)]);
    const w=W[size],h=w*780/1040,col=[0,1,2,0,2,0,1,2][pos],row=[0,0,0,1,1,2,2,2][pos],s=exe("ovDraw.box.style"),near=(got,want)=>a(got.endsWith("%")&&Math.abs(parseFloat(got)-want)<.001,got+" "+want);
    near(s.left,([side,(1920-w)/2,1920-w-side][col]+w*20/1040)/19.2);near(s.top,([end,(1080-h)/2,1080-h-end][row]+h*9/780)/10.8);near(s.width,w*1000/1040/19.2)}}
  /* the same place again asks nothing; several changes while one is being saved: only the last one follows */
  let n=posts().length;await press(ID.ovpos,7);a.equal(posts().length,n);
  holdSave=true;const saving=press(ID.ovpos,0);await settle();press(ID.ovpos,1);press(ID.ovpos,2);press(ID.ovsize,0);a.equal(posts().length,n+1);
  ov.pos=5;await runTask(timer());a.equal(exe("OV.pos"),2);                    /* what AnyPad says now does not undo it */
  holdSave=false;releaseSave();await saving;await settle();a.equal(posts().length,n+2);a.equal(posts().at(-1),"/api/overlay?on=1&pos=2&size=0&op=100");a.equal(exe("OV.pos"),2);
  /* the slider: sent when it is let go */
  n=posts().length;for(const v of [90,75,60]){ID.ovop.value=String(v);ID.ovop.oninput();a.equal(ID.ovopv.textContent,v+"%")}a.equal(posts().length,n);a.equal(exe("ovDraw.box.style.opacity"),"0.6");
  await runTask(timer());a.equal(ID.ovop.value,"60");ID.ovop.onchange();await settle();a.equal(posts().at(-1),"/api/overlay?on=1&pos=2&size=0&op=60");a.equal(posts().length,n+1);
  /* it did not save */
  failMode=true;await ID.ovon.onclick();await settle();a.equal(line(),"Não foi possível salvar.");failMode=false;await runTask(timer());a.equal(ID.ovon.attrs["aria-checked"],"true");a(!line().startsWith("Não"));
  /* the program turned it off after a failure */
  for(const [why,text] of [[1,"A tela do PS5 reiniciou, e o overlay foi desligado."],[2,"O desenho do controle não respondeu. Baixe o log na aba Sistema."],[3,"O overlay não conseguiu entrar no jogo"],[4,"O PS5 travou da última vez"]]){
   Object.assign(ov,{on:0,run:0,ov:{pid:9,st:5,why,src:255}});await runTask(timer());a(line().startsWith(text)&&(why===2||line().endsWith("Ligue de novo para tentar outra vez.")),line());a.equal(ID.ovst.className,"hint bad");a.equal(ID.ovon.attrs["aria-checked"],"false")}
  /* another tab or a hidden page: no more questions; back again: at once, and one timer only */
  n=own().length;D.hidden=true;fire("visibilitychange");await settle();a(![...tasks.values()].some(t=>t.fn.name==="ovLoop"));D.hidden=false;fire("visibilitychange");await settle();a.equal(own().length,n+1);
  ctx.show("sys");await settle();a(![...tasks.values()].some(t=>t.fn.name==="ovLoop"));ctx.show("ov");ctx.show("ov");await settle();a.equal([...tasks.values()].filter(t=>t.fn.name==="ovLoop").length,1);
  pad.buttons=["cross","l1"];pad.rx=170;ctx.show("prec");await settle()}
 ctx.show("pads");await settle();a.equal(ID.testbar.parentNode.id,"homeTest");a.equal(ID.protect.parentNode.id,"homeProtect");
 state.pads=[];state.paired=[];await ctx.refresh();a.equal(exe("cards.size"),0);a.equal(ID.pslot.value,"-1");a(ID.tstart.disabled);a(ID.pads.firstChild.classList.contains("noDevice"));
 a.equal(exe("DG.ev.filter(e=>e.k.startsWith('erro:')).length"),0);
}
(async()=>{await run(false);await run(true);console.log("UI simulation passed (active, idle, profiles, charts, centre, overlay, tab races, offline).")})().catch(e=>{console.error(e);process.exitCode=1});
