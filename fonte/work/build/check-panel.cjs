const fs=require('fs'),z=require('zlib'),vm=require('vm'),assert=require('node:assert/strict');
const bin=fs.readFileSync('build/web.bin'),html=z.gunzipSync(bin.subarray(bin.indexOf('\r\n\r\n')+4)).toString();
const scripts=Array.from(html.matchAll(/<script>([\s\S]*?)<\/script>/ig),m=>m[1]);
scripts.forEach(s=>new vm.Script(s));
const js=scripts.at(-1),nodes=new Map();
for(const match of html.slice(0,html.indexOf('</main>')).matchAll(/<[^<>]*\bid="([^"]+)"[^<>]*>/g)){
  let id=match[1];assert(!nodes.has(id),id);nodes.set(id,{id,classList:{toggle(){},remove(){}},setAttribute(k,v){this[k]=v},style:{},lastChild:{},textContent:"",disabled:match[0].includes(" disabled"),hidden:match[0].includes(" hidden"),value:"0"})
}
const $=id=>{assert(nodes.has(id),'missing '+id);return nodes.get(id)};
const state={version:'1.0.0',bluetooth:'ok',running:true,pairing:0,pair_classic:false,reason:'',pads:[],paired:[{vid:'054c',pid:'09cc',le:false,connected:false}]};
const model={btyield:0,pauses:1,left:0,sys_ev:0,sys_acl:0,own_ev:8,own_acl:4000,func:0,nfunc:2,shared:1,guard:2,listen:0,pending:0,stopping:0};
let posts=[],failure=false;
async function fetch(path,opts){
  assert.equal(opts.headers['X-AnyPad'],'1');
  if(opts.method==='POST'){
    posts.push(path);
    if(!failure){
      if(path==='/api/resume?id=2')Object.assign(model,{guard:1,left:0,why:0});
      if(path==='/api/listen')Object.assign(model,{guard:0,listen:20,pending:40});
      if(path==='/api/dualsense')Object.assign(model,{guard:3,why:3,left:30,total:30,windows:1,seen:0});
    }
  }
  const failed=failure && path!=='/api/state';
  return {ok:!failed,status:failed?409:200,json:async()=>({'/api/state':state,'/api/btsys':model,'/api/btfunc':{btfunc:2}}[path]||{ok:1})}
}
/* the black capsule at the top: what AnyPad is doing now */
const capsule=(text,cls)=>{const s=$('status');assert.equal(s.lastChild.textContent,text);assert.equal(s.className,cls);assert.equal(s['aria-live'],cls==='busy'?'off':'polite')};
const noop=()=>{},L=(t,...a)=>t.replace(/\{(\d)\}/g,(m,i)=>a[i]),ctx=vm.createContext({$,L,document:{},setTimeout,clearTimeout,fetch,AbortController,performance,OFF:false,busy:0,dg:noop,dgApi:noop,dgState:noop,slotsOption:noop,syncSlots:noop,TM:{on:0},fxNow:()=>"leve",lastActivity:-2000,tab:'conn',frames:0,t0:performance.now(),npads:0,lastPads:[],DG:{}});
const part=(a,b)=>{assert(js.includes(a)&&js.includes(b)&&js.indexOf(b)>js.indexOf(a));return js.slice(js.indexOf(a),js.indexOf(b))};
vm.runInContext(part('function set(e,k,v)','/* ---------- diagnostics')+part('function setStatus(txt,cls)','async function loop()')+part('function guardText(r)','$("exit").onclick'),ctx);
ctx.scheduleRefresh=noop;
async function refresh(text){
 await ctx.refresh();
 const s=$('protectStatus').textContent;
 console.log('panel:',s);
 assert(s.includes(text),text)
}
(async()=>{
 await refresh('Bluetooth liberado para o PS5');
 assert.equal($("btf").value,'1');assert($('btf').disabled);
 assert(!$('protect').hidden&&!$('reconnectRow').hidden&&$('reserveRow').hidden);
 await $('listen').onclick();await refresh('Faltam 20 s.');assert($('listen').disabled);
 state.pads=[{slot:0}];Object.assign(model,{guard:1,listen:0,pending:-1});
 await refresh('Aguardando o Bluetooth do PS5.');assert($('reserve').disabled);
 model.pending=0;await refresh('DualSense livre para conectar.');
 assert($('reconnectRow').hidden&&!$('reserveRow').hidden&&!$('reserve').disabled);
 await $('reserve').onclick();await refresh('Aperte PS no DualSense. Os controles do AnyPad voltam em 30 s.');
 assert.equal($('windowFill').style.transform,'scaleX(1)');capsule('DualSense · 30 s','busy');
 assert($('reserveRow').hidden&&$('pair').disabled);
 Object.assign(model,{guard:1,left:0,why:0});await refresh('DualSense livre para conectar.');
 assert(!$('pair').disabled&&!$('reserve').disabled);capsule('Em execução','on');
 for(const [why,text] of [[1,'Aperte PS de novo no DualSense.'],[2,'O PS5 está desligando um controle.'],[4,'O PS5 está desligando um controle.'],
   [5,'Um controle está conectando ao PS5.'],[6,'Aperte PS de novo no DualSense.'],[8,'Aperte PS de novo no DualSense.']]){
   Object.assign(model,{guard:3,left:2,total:3,why,windows:2});await refresh(text+' Os controles do AnyPad voltam em 2 s.');
   assert($('reserveRow').hidden&&$('pair').disabled&&!$('resumeRow').hidden&&!$('resume').disabled);
 }
 assert(!$('clock').hidden);assert.equal($('clock').textContent,'2 s');assert.equal($('windowFill').style.transform,'scaleX(0.6666666666666666)');
 await $('resume').onclick();await refresh('DualSense livre para conectar.');
 assert($('resumeRow').hidden&&$('clock').hidden&&$('windowTrack').hidden&&!$('pair').disabled&&!$('reserveRow').hidden);
 Object.assign(model,{guard:3,left:9,total:30,why:6,seen:1,windows:3});
 await refresh('O PS5 encontrou o DualSense. Os controles do AnyPad voltam em 9 s.');
 assert.equal($('windowFill').style.transform,'scaleX(0.3)');
 Object.assign(model,{guard:1,left:0,seen:0,why:0});await refresh('DualSense livre para conectar.');
 assert.deepEqual(posts,['/api/listen','/api/dualsense','/api/resume?id=2']);
 /* another kind of pad: AnyPad holds the events, and the button works too */
 Object.assign(model,{guard:0});await refresh('O AnyPad está usando o Bluetooth.');assert(!$('reserveRow').hidden&&!$('reserve').disabled);
 model.guard=2;await refresh('Bluetooth liberado para o PS5.');assert($('reserveRow').hidden);model.guard=1;
 failure=true;await $('reserve').onclick();assert($('protectStatus').textContent.includes('Não deu certo agora'));
 await refresh('Sem resposta do AnyPad');assert($('reserve').disabled);
 failure=false;state.pairing=4;await refresh('Busca em andamento');capsule('Novo controle · 4 s','busy');assert($('reserveRow').hidden&&!$('pairinfo').hidden);
 state.pairing=0;model.btyield=1;model.guard=0;await refresh('desativada');assert($('reserveRow').hidden);
 model.shared=0;await ctx.refresh();assert($('protect').hidden&&!$('btf').disabled);
 /* no Bluetooth; on its way; a window seen from another tab */
 Object.assign(state,{running:false,bluetooth:'failed'});await ctx.refresh();capsule('Sem Bluetooth','off');
 state.bluetooth='trying';await ctx.refresh();capsule('Iniciando…','off');
 Object.assign(state,{running:true,bluetooth:'ok'});await ctx.refresh();capsule('Em execução','on');
 ctx.tab='pads';ctx.npads=1;ctx.lastActivity=-3000;assert.equal(ctx.refreshDelay(),140);
 ctx.lastActivity=performance.now();assert.equal(ctx.refreshDelay(),48);
 ctx.TM.on=1;assert.equal(ctx.refreshDelay(),48);ctx.TM.on=0;
 ctx.fxNow=()=>"completo";assert.equal(ctx.refreshDelay(),40);ctx.fxNow=()=>"leve";
 ctx.npads=0;assert.equal(ctx.refreshDelay(),800);
 console.log('panel transitions and headers passed. Original script count',scripts.length)
})().catch(e=>{console.error(e);process.exit(1)})
