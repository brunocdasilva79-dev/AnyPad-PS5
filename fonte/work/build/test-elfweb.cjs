// The page and the languages as the ELF's own web server delivers them (src/test/run_web.c), then
// opened by a browser. Usage, from fonte/work, after reproduzir.sh (which runs the --http part):
//   node build/test-elfweb.cjs [--http]        --http: only the requests, no Playwright needed
const fs=require('fs'),http=require('http'),zlib=require('zlib'),{spawn}=require('child_process'),ONLY=process.argv.includes('--http');
const ELF='build/AnyPad-PS5-v2.elf',DIR='build/webdir',URL0='http://127.0.0.1:8095',sleep=ms=>new Promise(r=>setTimeout(r,ms));
const UA='Mozilla/5.0 (PlayStation; PlayStation 5/13.60) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.0 Safari/605.1.15';
let ok=0,bad=0;const T=(c,n,x)=>{c?ok++:(bad++,console.log('FAIL',n,x===undefined?'':JSON.stringify(x)))};
let slowest=0;                            // ms: a connection that finds no room in the server's queue waits a second
const get=(path,o={})=>new Promise((res,rej)=>{const t0=Date.now(),r=http.request(URL0+path,{method:o.m||'GET',headers:o.h||{},agent:false},a=>{const b=[];a.on('data',d=>b.push(d));a.on('end',()=>{slowest=Math.max(slowest,Date.now()-t0);res({s:a.statusCode,h:a.headers,b:Buffer.concat(b)})})});r.on('error',rej);r.end()});
const saved=()=>{try{return fs.readFileSync(DIR+'/lang','utf8').trim()}catch(e){return ''}};
(async()=>{
 fs.rmSync(DIR,{recursive:true,force:true});fs.mkdirSync(DIR);
 const srv=spawn('build/run_web',[ELF,DIR],{stdio:['ignore','pipe','inherit']});let died='';srv.on('exit',(c,s)=>died=`code ${c} signal ${s}`);
 await new Promise(r=>srv.stdout.once('data',r));
 try{
  // every file, byte for byte
  const root=await get('/');T(root.s===200&&root.h['content-encoding']==='gzip'&&zlib.gunzipSync(root.b).equals(fs.readFileSync('src/index.html')),'the page is src/index.html');
  const files=fs.readdirSync('build/lang').filter(f=>f.endsWith('.js'));T(files.length===28,'28 files',files.length);
  for(const f of files){const a=await get('/idiomas/'+f);T(a.s===200&&/^text\/javascript/.test(a.h['content-type'])&&zlib.gunzipSync(a.b).equals(fs.readFileSync('build/lang/'+f)),f,[a.s,a.h['content-type']])}
  for(const p of ['/idiomas/','/idiomas/pt-BR.js','/idiomas/zz.js','/idiomas/en.jsx','/idiomas/EN.js','/idiomas/en','/idiomas/en.js/','/idiomas/'+'a'.repeat(240)+'.js']){const a=await get(p);T(a.s===404,'404 '+p.slice(0,30),a.s)}
  // the page's letters and backgrounds
  const looks=fs.readdirSync('src/visual').filter(f=>/\.(woff|jpg|webp)$/.test(f)),same=(f,a)=>a.s===200&&a.h['content-type']===(f.endsWith('jpg')?'image/jpeg':f.endsWith('webp')?'image/webp':'font/woff')&&!a.h['content-encoding']&&a.b.equals(fs.readFileSync('src/visual/'+f));
  T(looks.length===14,'14 letters, backgrounds and pictures of the controller',looks);
  for(const f of looks){const a=await get('/visual/'+f);T(same(f,a),f,[a.s,a.h['content-type'],a.b.length])}
  for(const p of ['/visual/','/visual/inter-400','/visual/inter-400.woff/','/visual/Inter-400.woff','/visual/visual.py','/visual','/visual/'+'a'.repeat(240)]){const a=await get(p);T(a.s===404,'404 '+p.slice(0,30),a.s)}
  T((await get('/visual/inter-400.woff',{m:'POST',h:{'X-AnyPad':'1'}})).s===404,'letters are only read');
  {const t=Date.now(),q=[...looks,...looks,...looks,...looks];let good=0;const n=q.length;await Promise.all([1,2,3,4,5,6].map(async()=>{let f;while(f=q.pop()){const a=await get('/visual/'+f);good+=same(f,a)}}));
   T(good===n,'letters and backgrounds, six at a time',good);console.log(`${n} letters and backgrounds, six at a time: ${Date.now()-t} ms`)}
  // six at a time, as a browser asks; then more at once than the server has places for: the refused ones ask again
  {const t=Date.now(),q=files.concat(files,files);let good=0;const n=q.length;await Promise.all([1,2,3,4,5,6].map(async()=>{let f;while(f=q.pop()){const a=await get('/idiomas/'+f);good+=a.s===200&&zlib.gunzipSync(a.b).equals(fs.readFileSync('build/lang/'+f))}}));
   T(good===n,'six at a time',good);T(slowest<900,'nobody waits for a place in the queue',slowest);console.log(`${n} files, six at a time: ${Date.now()-t} ms`)}
  {const t=Date.now();let again=0;const one=async f=>{for(let i=0;i<40;i++){try{const a=await get('/idiomas/'+f);if(a.s===200&&zlib.gunzipSync(a.b).equals(fs.readFileSync('build/lang/'+f)))return 1;if(a.s===200)return 0}catch(e){}again++;await sleep(25)}return 0};
   const r=await Promise.all(files.slice(0,16).map(one));T(r.every(x=>x),'16 requests at once',r.filter(x=>!x).length);console.log(`16 at once: ${Date.now()-t} ms, ${again} asked again`)}
  // the setting
  T(JSON.parse((await get('/api/lang')).b).lang==='pt-BR','no setting: Portuguese');
  T((await get('/api/lang?v=ja',{m:'POST'})).s===403&&saved()==='','a post without the page\'s header is refused');
  T((await get('/api/lang?v=zz',{m:'POST',h:{'X-AnyPad':'1'}})).s===400&&saved()==='','a language that does not exist is refused');
  // a browser
  if(!ONLY){const b=await require('playwright').chromium.launch({args:['--no-sandbox']});
  for(const [loc,want,ua] of [['ja-JP','ja',UA],['pt-BR','pt-BR',UA],['es-MX','es-419',UA],['ar-SA','ar',UA],['fr-CA','fr',UA],['zh-HK','zh-TW',UA],['nb-NO','no',UA],['xh-ZA','en',UA]]){
   const c=await b.newContext({locale:loc,userAgent:ua,viewport:{width:1540,height:700}}),p=await c.newPage(),errs=[],lost=[];
   p.on('pageerror',e=>errs.push(e.message));p.on('requestfailed',r=>lost.push(r.url()));
   await p.goto(URL0+'/');const got=await p.evaluate(()=>LANG);T(got===want,loc+' opens in '+want,got);
   await sleep(3600);T(saved()===want,loc+': the notices follow the page',saved());
   for(const t of ['pads','prec','ov','conn','sys']){await p.evaluate(t=>show(t),t);await sleep(250)}
   T(!errs.length,loc+': no page errors',errs);T(!lost.some(u=>/idiomas|visual/.test(u)),loc+': the files loaded',lost);
   T(await p.evaluate(()=>document.fonts.ready.then(()=>[400,600,700].every(w=>[...document.fonts].some(f=>f.family==='AnyUI'&&+f.weight===w&&f.status==='loaded')))),loc+': the page has its letters');
   if(loc==='fr-CA'){await p.evaluate(()=>show('sys'));await p.selectOption('#lang','de');await sleep(1500);T(await p.evaluate(()=>LANG)==='de'&&saved()==='de','the picker changes the page and the notices',saved());
    await p.reload();await sleep(400);T(await p.evaluate(()=>LANG)==='de','the choice stays');await p.evaluate(()=>show('sys'));await p.selectOption('#lang','');await sleep(1500);T(await p.evaluate(()=>LANG)==='fr'&&saved()==='fr','Automatic goes back',saved())}
   await c.close()}
  // a phone reads in its own language and does not touch the console's notices, until someone uses the picker there
  {const c=await b.newContext({locale:'ko-KR',viewport:{width:390,height:844}}),p=await c.newPage(),was=saved();await p.goto(URL0+'/');await sleep(3600);T(await p.evaluate(()=>LANG)==='ko'&&saved()===was,'a phone in another language',saved());
   await p.evaluate(()=>show('sys'));await p.selectOption('#lang','it');await sleep(1200);T(await p.evaluate(()=>LANG)==='it'&&saved()==='it','the picker on a phone',saved());
   await p.evaluate(()=>show('sys'));await p.selectOption('#lang','');await sleep(1200);T(await p.evaluate(()=>LANG)==='ko'&&saved()==='ko','Automatic on a phone goes back at once',saved());await c.close()}
  // the server is slow or drops the file: the page still opens, in Portuguese
  {const c=await b.newContext({locale:'ja-JP',userAgent:UA}),p=await c.newPage(),errs=[];p.on('pageerror',e=>errs.push(e.message));await p.route('**/idiomas/**',r=>r.abort());await p.goto(URL0+'/');await sleep(600);
   T(await p.evaluate(()=>LANG)==='pt-BR'&&/Controles/.test(await p.textContent('nav'))&&!errs.length,'without the file: Portuguese',errs);await c.close()}
  await b.close()}
  T(!died,'the server is still up',died);
 }finally{srv.kill()}
 console.log(`${ok} passed, ${bad} failed`);process.exit(bad?1:0)})().catch(e=>{console.error(e);process.exit(1)});
