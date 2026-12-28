const http = require("http"),fs = require("fs"),assert=require("node:assert/strict"),{chromium}=require('playwright');
const page=fs.readFileSync('build/web.bin');
const isPS5="Mozilla/5.0 (PlayStation; PlayStation 5/6.02) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/6.02 Safari/605.1.15";
async function run(browser,width,height,mobile){
 const model={btyield:0,pauses:1,left:0,sys_ev:0,sys_acl:0,own_ev:8,own_acl:4000,func:0,nfunc:2,shared:1,guard:2,listen:0,pending:0,stopping:0};
 const posted=[],errors=[];
 const pad={slot:1,addr:'11:22:33:44:55:66',profile:'DualShock 4',vid:'054c',pid:'09cc',buttons:[],lx:128,ly:128,rx:128,ry:128,l2:0,r2:0};
 const state={version:'v2',bluetooth:'ok',running:true,pairing:0,pair_classic:false,reason:'',pads:[],paired:[{addr:pad.addr,vid:'054c',pid:'09cc',le:false,connected:false}]};
 const mocks={state,btsys:model,btfunc:{btfunc:2},bind:{mode:'auto'},send:{send:2},ds4rate:{ds4:8},touchpad:{tp:0},btlink:{btlink:0},sticks:{st:[0,0,100,0,0,100]}};
 const server=http.createServer((q,r)=>{
   if(q.url==='/')return q.socket.end(page);
   if(q.url.startsWith('/visual/')&&fs.existsSync('src'+q.url)){r.writeHead(200,{'Content-Type':q.url.endsWith('jpg')?'image/jpeg':q.url.endsWith('webp')?'image/webp':'font/woff'});return r.end(fs.readFileSync('src'+q.url))}
   if(q.url.startsWith('/idiomas/')){r.writeHead(200,{'Content-Type':'text/javascript; charset=utf-8'});return r.end(fs.existsSync('build/lang'+q.url.slice(8))?fs.readFileSync('build/lang'+q.url.slice(8)):'')}
   let which=q.url.split('?')[0].split('/').at(-1);
   if(q.method==='POST'&&which!=='note'){
     if(q.headers['x-anypad']!=='1')errors.push('wrong header');
     posted.push(which);
     if(which==='resume'){
       if(q.url!=='/api/resume?id=2')errors.push('wrong window');
       Object.assign(model,{guard:1,left:0,why:0});
     }
     if(which==='listen')Object.assign(model,{guard:0,listen:20,pending:40});
     if(which==='dualsense')Object.assign(model,{guard:3,why:3,left:30,total:30,windows:1,seen:0});
   }
   r.writeHead(200,{'Content-Type':'application/json'});r.end(JSON.stringify(mocks[which]||{ok:1}))
 });
 await new Promise(res=>server.listen(0,'127.0.0.1',res));
 const pg=await browser.newPage({viewport:{width,height},isMobile:mobile,hasTouch:mobile,locale:'pt-BR',...(!mobile?{userAgent:isPS5}:{})});
 pg.setDefaultTimeout(6000);
 pg.on('pageerror',e=>errors.push(e.message));
 pg.on('console',x=>{if(x.type()==='error')errors.push(x.text())});
 const waitFor=async text=>{await pg.waitForFunction(t=>document.getElementById('protectStatus').textContent.includes(t),text);console.log(width,await pg.innerText('#protectStatus'))};
 try{
   await pg.goto('http://127.0.0.1:'+server.address().port);
   await pg.click('nav button[data-t=conn]');
   await waitFor('Bluetooth liberado para o PS5.');
   assert.equal(await pg.inputValue('#btf'),'1');assert(await pg.isDisabled('#btf'));
   assert(await pg.isVisible('#listen'));assert(!await pg.isVisible('#reserve'));
   await pg.click('#listen');
   await waitFor('Faltam 20 s.');
   assert(await pg.isDisabled('#listen'));
   state.pads=[pad];state.paired[0].connected=true;Object.assign(model,{guard:1,listen:0,pending:-1});
   await waitFor('Aguardando o Bluetooth do PS5.');assert(await pg.isDisabled('#reserve'));
   model.pending=0;await waitFor('DualSense livre para conectar.');
   assert(!await pg.isVisible('#listen'));assert(await pg.isVisible('#reserve'));assert(await pg.isEnabled('#reserve'));
   assert(await pg.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
   await pg.screenshot({path:'build/web-'+width+'.png'});
   await pg.click('#reserve');await waitFor('Aperte PS no DualSense. Os controles do AnyPad voltam em 30 s.');
   assert(!await pg.isVisible('#reserve'));assert(await pg.isDisabled('#pair'));
   Object.assign(model,{guard:1,left:0});await waitFor('DualSense livre para conectar.');
   assert(await pg.isEnabled('#pair'));assert(await pg.isEnabled('#reserve'));
   Object.assign(model,{guard:3,left:3,total:3,windows:2,why:2});await waitFor('O PS5 está desligando um controle. Os controles do AnyPad voltam em 3 s.');
   assert(!await pg.isVisible('#reserve'));assert(await pg.isDisabled('#pair'));
   assert(await pg.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
   await pg.screenshot({path:'build/web-auto-'+width+'.png'});
   assert(await pg.isVisible('#resume'));assert(await pg.isEnabled('#resume'));
   await pg.click('#resume');
   await waitFor('DualSense livre para conectar.');
   assert(!await pg.isVisible('#resume'));
   Object.assign(model,{guard:3,left:30,total:30,why:6,windows:3});
   await waitFor('Aperte PS de novo no DualSense.');
   Object.assign(model,{left:10,seen:1});await waitFor('O PS5 encontrou o DualSense. Os controles do AnyPad voltam em 10 s.');
   await pg.screenshot({path:'build/web-seen-'+width+'.png'});
   Object.assign(model,{guard:1,left:0,why:0,seen:0});await waitFor('DualSense livre para conectar.');
   assert(await pg.isEnabled('#pair'));assert(await pg.isEnabled('#reserve'));
   assert.deepEqual(posted.filter(x=>x!=='lang'),['listen','dualsense','resume']);assert.equal(posted.includes('lang'),!mobile);assert.deepEqual(errors,[]);
   console.log(width+'x'+height+' UI OK');
 }catch(e){console.error(width,errors,await pg.textContent('#protectStatus'));throw e}
 finally{await pg.close();server.close()}
}
(async()=>{const exe=process.env.CHROMIUM||(fs.existsSync('/usr/bin/chromium')?'/usr/bin/chromium':undefined);
 const b=await chromium.launch({...(exe?{executablePath:exe}:{}),args:['--no-sandbox']});
 try{const rs=await Promise.allSettled([run(b,360,800,true),run(b,1540,700,false)]);for(const r of rs){if(r.status==='rejected')throw r.reason}}finally{await b.close()}})().catch(e=>{console.error(e);process.exitCode=1});
