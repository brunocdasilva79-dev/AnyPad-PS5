const fs=require('fs'),z=require('zlib'),vm=require('vm'),assert=require('node:assert/strict');
const bin=fs.readFileSync('build/web.bin'),html=z.gunzipSync(bin.subarray(bin.indexOf('\r\n\r\n')+4)).toString();
const scripts=Array.from(html.matchAll(/<script>([\s\S]*?)<\/script>/ig),m=>m[1]);
scripts.forEach(s=>new vm.Script(s));
const js=scripts.at(-1),nodes=new Map();
for(const match of html.slice(0,html.indexOf('</main>')).matchAll(/<[^<>]*\bid="([^"]+)"[^<>]*>/g)){
  let id=match[1];assert(!nodes.has(id),id);nodes.set(id,{id,classList:{toggle(){},remove(){}},style:{},lastChild:{},textContent:"",disabled:match[0].includes(" disabled"),hidden:match[0].includes(" hidden"),value:"0"})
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
      if(path==='/api/resume?id=2')Object.assign(model,{guard:1,left:0,early:0,auto:0});
      if(path==='/api/listen')Object.assign(model,{guard:0,listen:20,pending:40});
      if(path==='/api/dualsense')Object.assign(model,{guard:3,left:30,total:30,windows:1,seen:0});
    }
  }
  const failed=failure && path!=='/api/state';
  return {ok:!failed,status:failed?409:200,json:async()=>({'/api/state':state,'/api/btsys':model,'/api/btfunc':{btfunc:2}}[path]||{ok:1})}
}
const noop=()=>{},ctx=vm.createContext({$,document:{},setTimeout,clearTimeout,fetch,AbortController,performance,OFF:false,busy:0,dg:noop,dgApi:noop,dgState:noop,slotsOption:noop,syncSlots:noop,TM:{on:0},fxNow:()=>"leve",lastActivity:-2000,tab:'conn',frames:0,t0:performance.now(),npads:0,lastPads:[],DG:{}});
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
 state.pads=[{slot:0}];Object.assign(model,{guard:1,listen:0,pending:1});
 await refresh('Leituras pendentes');assert($('reserve').disabled);
 model.pending=0;await refresh('Eventos liberados para o PS5.');
 assert($('reconnectRow').hidden&&!$('reserveRow').hidden&&!$('reserve').disabled);
 await $('reserve').onclick();await refresh('Aperte PS no DualSense. O controle de PS4 volta em 30 s.');
 assert.equal($('windowFill').style.transform,'scaleX(1)');
 assert($('reserveRow').hidden&&$('pair').disabled);
 Object.assign(model,{guard:1,left:0});await refresh('Eventos liberados para o PS5.');
 assert(!$('pair').disabled&&!$('reserve').disabled);
 Object.assign(model,{guard:3,left:20,total:20,auto:1,windows:2,early:1,pending:0,stopping:3});await refresh('Leituras pendentes · 3');
 assert($('resume').disabled);
 assert(!$('clock').hidden);assert.equal($('clock').textContent,'20 s');assert.equal($('windowFill').style.transform,'scaleX(1)');
 model.stopping=0;await refresh('Pausa antecipada. Aperte PS no DualSense. O controle de PS4 volta em 20 s.');
 assert($('reserveRow').hidden&&$('pair').disabled);
 Object.assign(model,{guard:1,left:0,auto:0});await refresh('Eventos liberados para o PS5.');
 assert(!$('pair').disabled&&!$('reserve').disabled&&!$('reserveRow').hidden);
 assert($('resumeRow').hidden);
 Object.assign(model,{guard:3,left:5,total:45,auto:1,early:0,windows:2});
 await refresh('Se o DualSense ainda não conectou, aperte PS de novo.');
 assert(!$('resumeRow').hidden&&!$('resume').disabled);
 assert.equal($('clock').textContent,'5 s');
 await $('resume').onclick();await refresh('Eventos liberados para o PS5.');
 assert($('resumeRow').hidden);
 assert($('clock').hidden);assert($('windowTrack').hidden);
 Object.assign(model,{guard:3,left:9,total:30,auto:0,early:0,seen:1,windows:3});
 await refresh('O PS5 encontrou o DualSense. O controle de PS4 volta em 9 s.');
 assert.equal($('windowFill').style.transform,'scaleX(0.3)');
 Object.assign(model,{guard:1,left:0,seen:0});await refresh('Eventos liberados para o PS5.');
 assert.deepEqual(posts,['/api/listen','/api/dualsense','/api/resume?id=2']);
 failure=true;await $('reserve').onclick();assert($('protectStatus').textContent.includes('A pausa não começou'));
 await refresh('indisponível');assert($('reserve').disabled);
 failure=false;state.pairing=4;await refresh('Busca em andamento');assert($('reserveRow').hidden&&!$('pairinfo').hidden);
 state.pairing=0;model.btyield=1;model.guard=0;await refresh('desativada');
 model.shared=0;await ctx.refresh();assert($('protect').hidden&&!$('btf').disabled);
 ctx.tab='pads';ctx.npads=1;ctx.lastActivity=-3000;assert.equal(ctx.refreshDelay(),140);
 ctx.lastActivity=performance.now();assert.equal(ctx.refreshDelay(),55);
 ctx.TM.on=1;assert.equal(ctx.refreshDelay(),40);ctx.TM.on=0;
 ctx.npads=0;assert.equal(ctx.refreshDelay(),800);
 console.log('panel transitions and headers passed. Original script count',scripts.length)
})().catch(e=>{console.error(e);process.exit(1)})
