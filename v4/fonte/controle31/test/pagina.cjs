/* SPDX-License-Identifier: GPL-3.0-or-later
 * Testa a página com um AnyPad de mentira: as respostas são escolhidas aqui, para chegar aos estados
 * que a bancada não simula (busca Bluetooth, overlay, DualSense dividindo o rádio).
 * As linhas do registro são as que o ELF escreve; os endereços são inventados.
 * Executar em fonte/controle31 depois de build.py. Requer Node 20+ e Playwright no NODE_PATH.
 */
'use strict';
const {chromium}=require('playwright');
const {createServer}=require('node:http');
const {readFileSync,existsSync}=require('node:fs');
const {join,extname}=require('node:path');
const {setTimeout:delay}=require('node:timers/promises');
const assert=require('node:assert/strict');
let checks=0,base,browser;
const errors=[],posts=[],asked={};
function ok(c,label){assert.ok(c,label);++checks}
function eq(a,b,label){assert.deepEqual(a,b,label);++checks}
async function until(read,label,ms=5000){
    const end=Date.now()+ms;let last;
    while(Date.now()<end){last=await read();if(last){++checks;return last}await delay(25)}
    throw Error('Tempo esgotado em '+label+' (último: '+JSON.stringify(last)+')');
}

/* ---- o AnyPad de mentira */
const A='02:00:00:00:00:01',B='02:00:00:00:00:02',C='02:00:00:00:00:03';
const pad=(slot,profile,addr,more={})=>({slot,profile,vid:'054c',pid:'09cc',addr,battery:80,charging:false,
    lx:128,ly:128,rx:128,ry:128,l2:0,r2:0,buttons:[],...more});
const calm={running:true,pairing:0,pair_classic:false,bluetooth:'ok',reason:'',pads:[],paired:[]};
const radio={btyield:0,pauses:0,left:0,sys_ev:0,sys_acl:0,own_ev:0,own_acl:0,func:0,nfunc:2,freeMask:15,quietMask:0,usbMask:0,failedMask:0};
const shared={...radio,shared:1,guard:0,listen:0,pending:0,stopping:0,auto:0,windows:0,why:0,total:30,seen:0,cuts:0,log:0,ec:0,on:0,stalled:0,missing:0,leScan:0};
let S,R,V,LOG,FAIL;
function reset(){S={version:'v4',combo:'',physical:{readable:false,error:'',buttons:[]},...calm};R={...radio};
    V={on:0,pos:7,size:1,op:100,run:0,ov:null};LOG='';FAIL='';posts.length=0}
const line=(t,x)=>{LOG+='['+String(t).padStart(8)+'] '+x+'\n'};
const profile=slot=>({ok:1,slot,active:1,players:1,sid:1,rev:1,config:'00'.repeat(14)+'01'+'00'.repeat(49)+'640014'+'00bc02',
    usb:0,vid:1356,pid:2508,proto:0,copy:0,sub:0,native:1,arcade:0,readError:0,hold:0,holdTaken:0,seats:1,autoReady:0,autoBias:[0,0,0],
    sensor:0,source:0,samples:0,factory:0,bias:[0,0,0],cal:0,progress:0,gyro:[0,0,0],accel:[0,0,0],pose:[0,0,0,10000],buttons:0,raw:0,
    available:0,mapped:0,axes:[128,128,128,128,0,0],home:0,hits:0,step:0,test:0,reports:1,seq:0,virtualAxes:[128,128,128,128]});
const types={'.webp':'image/webp','.jpg':'image/jpeg','.woff':'font/woff','.js':'text/javascript; charset=utf-8'};
function answer(q,r){
    const u=new URL(q.url,'http://x'),p=u.pathname;
    const send=(code,type,body)=>{r.writeHead(code,{'Content-Type':type});r.end(body)};
    const json=(x,code=200)=>send(code,'application/json',JSON.stringify(x));
    asked[p]=(asked[p]||0)+1;
    if(q.method==='POST'){
        if(q.headers['x-anypad']!=='1')return json({error:'request'},403);
        if(p!=='/api/note'&&p!=='/api/lang')posts.push(q.url);
        if(FAIL&&p.startsWith(FAIL))return json({ok:0},409);
        if(p==='/api/overlay'){for(const [k,v] of u.searchParams)V[k]=+v;return json(V)}
        if(p==='/api/send')return json({send:+u.searchParams.get('v')});
        return json({ok:1,...Object.fromEntries(u.searchParams)});
    }
    if(p==='/')return send(200,'text/html; charset=utf-8',readFileSync('web/index.html'));
    if(p==='/perfis.js'||p==='/perfis.css')return send(200,p.endsWith('js')?types['.js']:'text/css',readFileSync('web'+p));
    if(p==='/perfis-text.js')return send(200,types['.js'],readFileSync('build/perfis-text.js'));
    if(p.startsWith('/idiomas/')&&existsSync('build'+p))return send(200,types['.js'],readFileSync('build'+p));
    if(p.startsWith('/visual/')&&existsSync('../..'+p))return send(200,types[extname(p)],readFileSync(join('../..',p)));
    if(p==='/api/state')return json(S);
    if(p==='/api/btsys')return json(R);
    if(p==='/api/overlay')return json(V);
    if(p==='/api/log')return send(200,'text/plain; charset=utf-8',LOG.slice(-6144));
    if(p.startsWith('/api/registro/')){
        const [,,,which,from]=p.split('/'),all=which==='1'?'['.padEnd(9)+'1] a vez anterior, '+A+'\n':LOG;
        return send(200,'text/plain; charset=utf-8',Buffer.from(all).subarray(+from,+from+32768));
    }
    if(p==='/api/perfil')return json(profile(+u.searchParams.get('slot')));
    if(p==='/api/precision')return json({slot:+u.searchParams.get('slot'),session:1,seq:0,live:0,hz:0,iavg:0,imin:0,imax:0,b:0,bs:0,s:[],dz:0,st:[0,0,100,0,0,100],sm:0,ns:0,da:0,dm:0,bp:0,bm:0,lk:0});
    const fixed={bind:{mode:'auto'},touchpad:{tp:0},ds4rate:{ds4:0},send:{send:0},btlink:{btlink:0},btyield:{btyield:0},btfunc:{btfunc:0},sticks:{st:[0,0,100,0,0,100]}};
    const k=p.replace('/api/','');
    if(fixed[k])return json(fixed[k]);
    json({error:'not found'},404);
}

/* ---- a página */
let accept=true;const asks=[];
async function open(w=1540,h=700,lang='pt-BR',ps5=true){
    const c=await browser.newContext({viewport:{width:w,height:h},locale:lang,...(ps5?{userAgent:
        'Mozilla/5.0 (PlayStation; PlayStation 5/13.60) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.0 Safari/605.1.15'}:{})});
    const p=await c.newPage();
    p.setDefaultTimeout(5000);
    p.on('pageerror',e=>errors.push([lang,e.message]));
    p.on('response',r=>{if(r.status()===404)errors.push([lang,r.url()])});
    p.on('dialog',d=>{asks.push(d.message());return accept?d.accept():d.dismiss()});
    await p.goto(base);
    await p.waitForSelector('#pads>*');
    return p;
}
const go=(p,t)=>p.click('nav [data-t="'+t+'"]');
const text=(p,s)=>p.locator(s).innerText();
const seen=(p,s)=>p.isVisible(s);
const says=(p,s,part,ms)=>until(async()=>(await text(p,s)).includes(part),s+' contém '+part,ms).catch(async e=>{throw Error(e.message+'\n  está: '+await text(p,s))});
const marks=(p,s)=>p.locator(s+' .ck').evaluateAll(a=>a.map(x=>x.classList.contains('ok')?'ok':x.classList.contains('on')?'on':'-').join(' '));
/* checkVisibility: o conteúdo de um <details> fechado ainda tem offsetParent no Chrome novo */
const visible=(p,s)=>p.locator(s).evaluateAll(a=>a.filter(x=>x.checkVisibility()).map(x=>x.id));

async function home(p){
    eq([await p.title(),await text(p,'#ver')],['AnyPad v4 · PS5','v4'],'nome da versão');
    eq(await p.locator('nav button').evaluateAll(a=>a.map(x=>x.dataset.t)),['pads','conn','prec','ov','sys'],'ordem do menu');
    /* o cartão: estado em palavras comuns, números guardados */
    S.pads=[pad(1,'DualShock 4',A)];S.paired=[{addr:A,vid:'054c',pid:'09cc',le:false,connected:true},{addr:B,vid:'1949',pid:'0402',le:true,connected:false}];
    R.freeMask=14;
    await p.waitForSelector('#pads .pad');
    await says(p,'#pads .meta','Bluetooth · Conectado');
    ok(!/bruta|ajustada/i.test(await text(p,'#pads .pad')),'sem jargão no cartão');
    ok(!await seen(p,'#pads .nums'),'números fechados');
    const gauges=()=>p.locator('#pads .gauge b').allTextContents();
    const shut=await gauges();
    S.pads=[pad(1,'DualShock 4',A,{lx:10,l2:255})];
    await delay(500);
    eq(await gauges(),shut,'fechados não gastam atualização');
    await p.click('#pads .vals summary');
    await until(async()=>(await gauges()).join()==='10,128,128,128,255,0','números ao abrir');
    S.pads=[pad(1,'DualShock 4',A,{lx:200})];
    await until(async()=>(await gauges())[0]==='200','números ao vivo');
    await p.reload();await p.waitForSelector('#pads .pad');
    ok(await seen(p,'#pads .nums'),'lembra que ficou aberto');
    await p.click('#pads .vals summary');
    eq(await p.locator('#pads .a31-pick').allInnerTexts(),['Giroscópio','Botão Home','Botões e arcade']);
    await says(p,'#pads .pad','Ajustar este controle');
    /* pareados: aqui só o que ajuda a jogar */
    eq(await p.locator('#paired tr').count(),2);
    ok(!await seen(p,'#paired .d'),'sem apagar por engano na tela inicial');
    ok(!await seen(p,'.players'),'as vagas ficam na aba Conectar');
    ok(await seen(p,'#addPad'));
    await p.click('#addPad');
    ok(await seen(p,'#t-conn'));
    ok(!await seen(p,'#addPad'),'já está na aba Conectar');
    ok(await seen(p,'.players'));
    eq(await p.locator('.players b').evaluateAll(a=>a.map(x=>x.dataset.status)),['on','free','free','free']);
    eq(await p.locator('#paired .d').count(),2);
    /* esquecer: pergunta antes, e só apaga com o sim */
    accept=false;asks.length=0;
    await p.locator('#paired .d').nth(1).click();
    await delay(150);
    eq(asks.length,1);ok(asks[0].includes('parear de novo'));
    ok(!posts.some(x=>x.includes('forget')),'não apagou');
    accept=true;
    await p.locator('#paired .d').nth(1).click();
    await until(()=>posts.includes('/api/forget?addr='+B),'apagou o escolhido');
    await go(p,'pads');
    ok(!await seen(p,'#paired .d'));
    /* avisos importantes continuam na tela inicial */
    S.pads=[1,2,3,4].map(i=>pad(i,'DualShock 4','02:00:00:00:00:1'+i));R.freeMask=0;
    await says(p,'#slotHome','quatro vagas');
    console.log('OK menu, cartão, números guardados e Pareados');
}

async function kinds(p){
    await go(p,'conn');
    const only=async(kind,id,part)=>{
        await p.click('#kind [data-v="'+kind+'"]');
        eq(await p.locator('#kind [aria-pressed=true]').evaluateAll(a=>a.map(x=>x.dataset.v)),[kind]);
        await until(async()=>(await visible(p,'#search .row button')).join()===id,'só o botão de '+kind);
        ok((await text(p,'#how')).includes(part),'instrução de '+kind);
    };
    await until(async()=>(await visible(p,'#search .row button')).join()==='pairps4','começa no PS4');
    await only('usb','','sozinho');
    await until(()=>p.locator('#pairrow').evaluate(e=>e.hidden),'linha de botões vazia não ocupa lugar');
    ok((await text(p,'#how')).includes('modo do controle'));
    await only('ds','','próprio PS5');
    await only('bt','pair','SYNC');
    await p.reload();await p.waitForSelector('#pads>*');await go(p,'conn');
    await until(async()=>(await visible(p,'#search .row button')).join()==='pair','lembra o tipo escolhido');
    await only('ps4','pairps4','SHARE + PS');
    eq(await text(p,'#pairinfo'),'','sem aviso sem motivo');
    /* sem poder buscar, diz por quê */
    S.pads=[1,2,3,4].map(i=>pad(i,'DualShock 4','02:00:00:00:00:1'+i));R.freeMask=0;
    await until(()=>p.isDisabled('#pairps4'),'sem vaga');
    await says(p,'#pairinfo','quatro vagas');
    S.pads=[];R={...shared,guard:3,left:17,windows:4,why:1};
    await says(p,'#pairinfo','vez do DualSense');
    ok(/1[5-7] s/.test(await text(p,'#pairinfo')));
    ok(await p.isDisabled('#pairps4'));
    R={...shared,pending:-1};
    await says(p,'#pairinfo','Aguardando o Bluetooth');
    R={...shared};
    await until(()=>p.isEnabled('#pairps4'),'livre de novo');
    eq(await text(p,'#pairinfo'),'');
    ok(await seen(p,'#connProtect #protect'),'cartão do DualSense nesta aba');
    R={...radio};
    /* só dois ajustes à vista */
    eq(await visible(p,'#t-conn select'),['bind','tp']);
    await p.click('#advanced summary');
    eq(await visible(p,'#t-conn select'),['bind','tp','ds4','send','btl','btf','bty']);
    await p.click('#advanced summary');
    console.log('OK tipos de controle, busca bloqueada com motivo e ajustes avançados');
}

/* uma busca: o que entra no registro e em que segundo; no fim, o texto e as etapas */
async function search(p,kind,steps,want,mark,more={}){
    reset();R=more.radio||R;
    line(1000,'web: listening on port 8080');
    await go(p,'pads');await go(p,'conn');
    await p.click('#kind [data-v="'+kind+'"]');
    const b=kind==='ps4'?'#pairps4':'#pair';
    await until(()=>p.isEnabled(b),'busca livre');
    posts.length=0;
    await p.click(b);
    await until(()=>posts.includes(kind==='ps4'?'/api/pair/ps4':'/api/pair'),'pedido da busca');
    S.pairing=60;S.pair_classic=kind==='ps4';
    line(2000,'pairing: searching for 60 s');
    await until(()=>seen(p,'#pairstop'),'parar busca');
    ok(!await seen(p,b),'um botão de cada vez');
    for(const step of steps){await step();S.pairing=Math.max(1,S.pairing-9)}
    if(!more.running){S.pairing=0;S.pair_classic=false}
    await says(p,'#pairinfo',want,9000);
    eq(await marks(p,'#pairsteps'),mark,'etapas de: '+want);
    if(!more.running)await until(()=>seen(p,b),'pode buscar de novo');
    return text(p,'#pairinfo');
}
const w=(...x)=>()=>{let t=3000;for(const s of x)line(t+=7,s)};
async function searches(p){
    const radioOn=w('le: scan for pairing (active, 50%)','inquiry: started','inquiry: controller answered status 0000');
    await search(p,'ps4',[radioOn,async()=>{await says(p,'#pairinfo','Buscando');eq(await marks(p,'#pairsteps'),'on - -')},
        w('found gamepad '+A+' (class 002508)','pad '+A+': connecting to pair'),
        async()=>{await says(p,'#pairinfo','Controle encontrado');eq(await marks(p,'#pairsteps'),'ok ok on')},
        ()=>{line(5000,'pairing: discovery stopped; existing pads stay connected');line(5000,'pad '+A+': ready as DualShock 4 in slot 0');
            S.pads=[pad(1,'DualShock 4',A)];S.paired=[{addr:A,vid:'054c',pid:'09cc',le:false,connected:true}]}],
        'Pronto! DualShock 4 é o J1.','ok ok ok');
    /* como no registro real de um controle BLE: recusada, sem resposta, e conecta na terceira */
    await search(p,'bt',[radioOn,w('found LE gamepad '+B,'le pad '+B+': connecting to pair','pad '+B+': connection refused (status 0x0c)',
        'found LE gamepad '+B,'le pad '+B+': connecting to pair','le pad '+B+': connected, handle 0x080','le pad '+B+': pairing failed: timed out',
        'pad '+B+': disconnecting (pairing failed)','pad '+B+': disconnected (reason 0x16)'),
        async()=>{await says(p,'#pairinfo','Tentando de novo')},
        w('found LE gamepad '+B,'le pad '+B+': connecting to pair'),
        async()=>{await says(p,'#pairinfo','Controle encontrado')},
        w('le pad '+B+': did not connect'),
        async()=>{await says(p,'#pairinfo','Tentando de novo')},
        w('found LE gamepad '+B,'le pad '+B+': connecting to pair','le pad '+B+': paired (legacy), keys stored'),
        async()=>{await says(p,'#pairinfo','Controle encontrado')},
        ()=>{S.pads=[pad(2,'Generic HID',B,{vid:'1949',pid:'0402'})]}],
        'Pronto! Generic HID é o J2.','ok ok ok');
    /* o resultado é daquela busca: some ao sair da aba, e ao escolher outro tipo */
    await go(p,'pads');await go(p,'conn');await delay(1200);
    eq([await text(p,'#pairinfo'),await seen(p,'#pairsteps')],['',false],'resultado antigo ao voltar');
    const none=await search(p,'bt',[radioOn],'Nenhum controle apareceu','ok - -');
    ok(none.includes('piscava'));
    await p.click('#kind [data-v=ps4]');
    eq([await text(p,'#pairinfo'),await seen(p,'#pairsteps')],['',false],'resultado antigo em outro tipo');
    await search(p,'bt',[],'a busca não começou','- - -');
    /* o registro correu demais entre duas leituras: não afirmar uma causa */
    await search(p,'bt',[()=>{for(let i=0;i<200;++i)line(4000+i,'klog: <118>enchimento de outra parte do sistema, sem relação com a busca')}],'Nenhum controle apareceu','ok - -');
    await search(p,'bt',[radioOn,w('inquiry: leaving identified DualSense '+C+' to the PS5')],'Só apareceu um DualSense','ok - -');
    await search(p,'bt',[radioOn,w('inquiry: '+C+' class 5a020c is not a gamepad, ignored')],'não são controles','ok - -');
    await search(p,'ps4',[radioOn,w('found gamepad '+A+' (class 002508)','pad '+A+': authentication failed (status 0x05)')],'recusou o pareamento','ok ok -');
    await search(p,'ps4',[radioOn,w('found gamepad '+A+' (class 002508)','pad '+A+': connection failed (status 0x04)')],'não terminou de conectar','ok ok -');
    await search(p,'bt',[radioOn,w('found LE gamepad '+B,'generic 1949:0402: nothing to press, so it is not in gamepad mode: refused')],'modo sem botões','ok ok -');
    await search(p,'bt',[radioOn,w('found LE gamepad '+B,'slot 0: nobody signed in, no virtual pad')],'usuário no PS5','ok ok -');
    await search(p,'bt',[radioOn,w('pairing: no free slot')],'quatro vagas','ok - -');
    /* parar é escolha da pessoa, não falha */
    await search(p,'bt',[radioOn,async()=>{await p.click('#pairstop');await until(()=>posts.includes('/api/pair/stop'),'parar')}],'Busca parada.','ok - -');
    /* um texto antigo do registro não vale para a busca de agora */
    reset();line(500,'pad '+A+': authentication failed (status 0x05)');
    await go(p,'pads');await go(p,'conn');
    S.pairing=60;line(2000,'pairing: searching for 60 s');radioOn();
    await says(p,'#pairinfo','Buscando');await delay(1200);S.pairing=0;
    await says(p,'#pairinfo','Nenhum controle apareceu',8000);
    /* a página viu a busca antes de a primeira linha dela chegar ao registro: a falha de antes não é desta */
    reset();line(500,'found gamepad '+A+' (class 002508)');line(501,'pad '+A+': authentication failed (status 0x05)');
    await go(p,'pads');await go(p,'conn');
    S.pairing=60;await says(p,'#pairinfo','Buscando');await delay(1500);
    eq(await marks(p,'#pairsteps'),'on - -','falha antiga não vira “encontrado”');
    line(2000,'pairing: searching for 60 s');radioOn();await delay(2600);S.pairing=0;
    await says(p,'#pairinfo','Nenhum controle apareceu',8000);
    /* aba aberta tarde demais, sem o começo da busca no registro: nem causa, nem “não apareceu” */
    reset();line(500,'found gamepad '+A+' (class 002508)');line(501,'pad '+A+': authentication failed (status 0x05)');
    await go(p,'pads');await go(p,'conn');
    S.pairing=60;await says(p,'#pairinfo','Buscando');await delay(1500);S.pairing=0;
    await says(p,'#pairinfo','terminou sem um controle novo',9000);
    /* o controle entrou depois do aviso de falha: o aviso muda; se ele sai, o aviso some */
    await search(p,'ps4',[radioOn,w('found gamepad '+A+' (class 002508)','pad '+A+': connection failed (status 0x04)')],'não terminou de conectar','ok ok -');
    S.pads=[pad(1,'DualShock 4',A)];await says(p,'#pairinfo','Pronto! DualShock 4 é o J1.');
    eq(await marks(p,'#pairsteps'),'ok ok ok');
    S.pads=[];await until(async()=>await text(p,'#pairinfo')==='','o aviso some com o controle');
    /* por cabo não há busca, mas a chegada também é confirmada, sem as etapas */
    reset();S.pads=[pad(1,'DualShock 4',A)];await go(p,'pads');await p.waitForSelector('#pads .pad');await go(p,'conn');await p.click('#kind [data-v=usb]');await delay(1300);
    eq(await text(p,'#pairinfo'),'','o que já estava ligado não é novidade');
    S.pads.push(pad(2,'Xbox',C,{vid:'045e',pid:'028e',battery:-1}));
    await says(p,'#pairinfo','Pronto! Xbox é o J2.');eq(await seen(p,'#pairsteps'),false);
    /* o pedido não foi aceito */
    reset();FAIL='/api/pair';await p.click('#kind [data-v=bt]');await until(()=>p.isEnabled('#pair'),'livre');
    await p.click('#pair');await says(p,'#pairinfo','Não deu certo agora');
    await delay(1300);ok((await text(p,'#pairinfo')).includes('Não deu certo'),'o aviso não some sozinho');
    FAIL='';
    /* fora da aba, ou sem busca, o registro não é lido */
    await delay(300);const before=asked['/api/log']||0;await delay(2200);
    eq(asked['/api/log']||0,before,'sem ler o registro à toa');
    console.log('OK busca passo a passo e o motivo de cada falha');
}

async function overlay(p){
    reset();await go(p,'ov');
    const show=async(v,part,mark,bad)=>{
        Object.assign(V,{on:1,run:9,ov:null},v);
        await says(p,'#ovst',part);
        await until(async()=>await marks(p,'#ovsteps')===mark,'etapas de '+part);
        eq(await p.locator('#ovst').evaluate(n=>n.classList.contains('bad')),!!bad,'cor de '+part);
    };
    const st=(n,why=0,more={})=>({ov:{pid:9,st:n,why,src:1,...more}});
    await show({on:0,run:0},'por cima de qualquer jogo','on - -');
    await show({run:2},'Ligando…','ok on -');
    await show({run:4},'carregador de payload','ok - -',1);
    await show({run:5},'não abriu','ok - -',1);
    await show(st(2),'Preparando','ok on -');
    await show(st(2,9),'está ocupada','ok on -');
    await show(st(6),'Feche o jogo','ok on -');
    await show(st(1),'Pronto. Agora abra o jogo.','ok ok on');
    await show(st(3),'Aparecendo no jogo.','ok ok ok');
    await show(st(4),'Escondido','ok ok ok');
    const whys=[,'reiniciou','não respondeu','não conseguiu entrar na tela','travou da última vez','parou dentro do desenho','pesado demais','recusou o desenho','Reinicie o PS5'];
    for(let i=1;i<whys.length;++i)await show({on:0,...st(5,i)},whys[i],'on - -',1);
    /* religar: o motivo antigo ainda está no arquivo, mas já não vale */
    await show({run:1,...st(5,5)},'Ligando…','ok on -');
    /* memória: só com um número medido, e sem acusar vazamento por pouco */
    await show(st(3),'Aparecendo no jogo.','ok ok ok');
    ok(!await seen(p,'#ovmem'));
    await show(st(3,0,{mb:412,up:3}),'Aparecendo no jogo.','ok ok ok');
    await says(p,'#ovmem','412 MB');ok((await text(p,'#ovmem')).includes('+3 MB'));
    ok(!(await text(p,'#ovmem')).includes('normal'));
    V.ov.up=70;await says(p,'#ovmem','mais do que o normal');
    const how=await text(p,'#ovhow');
    ok(how.includes('nenhum jogo aberto')&&how.includes('travar o jogo')&&how.includes('L3 + R3'),'regra nova e risco escritos');
    await p.click('#ovon');await until(()=>posts.some(x=>x.startsWith('/api/overlay?on=0')),'desligar');
    console.log('OK overlay: etapas, estados, motivos e memória');
}

async function precision(p){
    reset();S.pads=[pad(1,'DualShock 4',A)];R.freeMask=14;
    await go(p,'prec');
    ok(!await seen(p,'#mhz'),'medidas técnicas fechadas');
    await p.click('#measures summary');ok(await seen(p,'#mhz'));await p.click('#measures summary');
    eq(await marks(p,'#scsteps'),'- - -');
    await p.evaluate(()=>{P.hz=250;score()});eq(await marks(p,'#scsteps'),'ok - -');
    await p.evaluate(()=>{P.drift=2;score()});eq(await marks(p,'#scsteps'),'ok ok -');
    await p.evaluate(()=>{P.circ=5;score()});eq(await marks(p,'#scsteps'),'ok ok ok');
    for(const id of ['#aimCenter','#stsug','#pin'])ok(!await seen(p,id),'sem botão apagado: '+id);
    await p.evaluate(()=>{P.sug={Ldz:5};stSugShow()});ok(await seen(p,'#stsug'),'sugestão aparece quando existe');
    console.log('OK Precisão: três passos, medidas guardadas e sem botões apagados');
}

async function system(p){
    reset();line(1,'linha com '+A);
    await go(p,'sys');
    ok(await p.locator('#diag #downloadlog').count()===1,'o registro fica junto do diagnóstico');
    ok(!await seen(p,'#dgcopy')&&!await seen(p,'#dgsave'),'copiar só depois de gerar');
    await p.click('#dgmake');await until(()=>seen(p,'#dgcopy'),'relatório');
    const report=await p.inputValue('#dgtext');
    ok(!report.includes(A)&&report.includes('xx:xx:xx:xx:'),'endereço mascarado no relatório');
    const [d]=await Promise.all([p.waitForEvent('download'),p.click('#downloadlog')]);
    const file=readFileSync(await d.path(),'utf8');
    ok(file.includes('a vez anterior')&&file.includes('linha com'),'os dois registros, inteiros');
    ok(!file.includes(A),'endereço mascarado no arquivo');
    /* registro grande, em vários pedaços, sem perder nem repetir */
    LOG='';for(let i=0;i<4000;++i)line(i,'linha número '+i+' ação');
    const [d2]=await Promise.all([p.waitForEvent('download'),p.click('#downloadlog')]);
    const all=readFileSync(await d2.path(),'utf8').match(/linha número (\d+) ação/g);
    eq(all.length,4000,'inteiro');eq(new Set(all).size,4000,'sem repetir');
    console.log('OK Sistema: relatório e registro completo, sem endereços');
}

/* o que passa da borda, e as etapas que não ficaram em uma linha só. O selo de concluído sai 4 px da ficha de propósito */
const fits=p=>p.evaluate(()=>({over:[...document.querySelectorAll('.tab.on *')].filter(e=>e.checkVisibility()&&!e.closest('#tv,.stage,.a31-deck,.batt')&&
        (e.getBoundingClientRect().right>innerWidth+1||e.getBoundingClientRect().left<-1||e.scrollWidth>e.clientWidth+(e.matches('.ck.ok')?4:1)&&getComputedStyle(e).overflowX==='visible'&&e.clientWidth>0&&getComputedStyle(e).display!=='inline'))
        .map(e=>e.tagName+'#'+e.id+'.'+e.className+' '+e.textContent.trim().slice(0,30)).slice(0,5),
    rows:[...document.querySelectorAll('.tab.on .steps')].filter(e=>e.checkVisibility()&&new Set([...e.children].map(x=>x.offsetTop)).size>1).map(e=>e.id),
    wide:document.documentElement.scrollWidth>innerWidth,tall:document.documentElement.scrollHeight/innerHeight}));
/* todos os idiomas, na janela do PS5 e no menor celular: nada passa da borda */
const LANGS=['pt-BR','pt-PT','en-US','es-ES','es-MX','ar','cs-CZ','da-DK','de-DE','el-GR','fi-FI','fr-FR','hu-HU','id-ID','it-IT','ja-JP','ko-KR','nb-NO','nl-NL','pl-PL','ro-RO','ru-RU','sv-SE','th-TH','tr-TR','uk-UA','vi-VN','zh-CN','zh-TW'];
async function every(){
    for(const [w,h,ps5] of [[1540,700,true],[360,740,false]]){
        const bad=[];
        for(const lang of LANGS){
            reset();S.pads=[pad(1,'DualShock 4',A),pad(2,'Generic HID',B,{vid:'1949',pid:'0402',battery:-1})];
            S.paired=[{addr:A,vid:'054c',pid:'09cc',le:false,connected:true},{addr:B,vid:'1949',pid:'0402',le:true,connected:false}];R={...shared,freeMask:12};
            const p=await open(w,h,lang,ps5);
            for(const t of ['pads','conn','prec','ov','sys']){
                await go(p,t);
                if(t==='conn'){S.pairing=50;line(1,'pairing: searching for 60 s');line(2,'inquiry: started')}
                if(t==='ov')Object.assign(V,{on:1,run:9,ov:{st:1,why:0}});
                await delay(1100);
                const m=await fits(p);
                if(m.wide||m.over.length||m.rows.length)bad.push([lang,t,m.wide,m.over,m.rows]);
            }
            await p.context().close();
        }
        eq(bad,[],w+'x'+h);
        console.log('OK '+LANGS.length+' idiomas em '+w+'x'+h+', sem nada fora da borda');
    }
}

async function languages(){
    for(const [lang,rule] of [['en-US','en'],['es-ES','es'],['de-DE','en'],['ja-JP','en'],['pt-PT','pt']]){
        reset();const p=await open(1540,700,lang);
        const bad=await p.evaluate(rule=>NEW.filter(r=>L(r[0])!==r[rule==='pt'?0:rule==='en'?1:2]).map(r=>r[0]),rule);
        eq(bad,[],'textos novos em '+lang);
        await go(p,'ov');V.on=1;V.run=9;V.ov={st:1,why:0};
        await says(p,'#ovst',{en:'open the game',es:'abre el juego',pt:'abra o jogo'}[rule]);
        await p.context().close();
    }
    /* o espanhol da América sai do da Espanha: "control", "el PS5" e "presionado", como no arquivo dele */
    reset();const m=await open(1540,700,'es-MX');
    eq(await m.evaluate(()=>['Controle encontrado. Conectando…','Preparando a tela do PS5…',
        'Só apareceram aparelhos que não são controles. Ative o pareamento no controle e busque de novo.',
        'Só apareceu um DualSense. Ele conecta pelo próprio PS5: escolha “DualSense” acima.',
        'O overlay não conseguiu entrar na tela do PS5 e foi desligado.'].map(x=>L(x))),
       ['Control encontrado. Conectando…','Preparando la pantalla del PS5…',
        'Solo aparecieron aparatos que no son controles. Activa el emparejamiento en el control y busca de nuevo.',
        'Solo apareció un DualSense. Se conecta desde el propio PS5: elige “DualSense” arriba.',
        'El overlay no pudo entrar en la pantalla del PS5 y se desactivó.']);
    eq(await m.evaluate(()=>NEW.map(r=>L(r[0])).filter(x=>/mando|la PS5|puls[aeo]|propia|joystick|añad/i.test(x))),[]);
    await m.context().close();
    /* o cartão e o editor de cada controle falam o idioma também: inglês onde não há arquivo próprio */
    const EN=['Adjust this controller','Gyroscope','Home button','Buttons and arcade'];
    for(const [lang,want] of [['en-US',EN],['fr-FR',EN],['ar',EN.map(x=>'\u2066'+x+'\u2069')],['es-ES',['Ajustar este mando','Giroscopio','Botón Home','Botones y arcade']],
        ['es-MX',['Ajustar este control','Giroscopio','Botón Home','Botones y arcade']],['pt-PT',['Ajustar este controle','Giroscópio','Botão Home','Botões e arcade']]]){
        reset();S.pads=[pad(1,'DualShock 4',A)];
        const q=await open(1540,700,lang);await q.waitForSelector('#pads .a31-pick');
        eq(await q.locator('#pads .a31-adjust, #pads .a31-pick').allTextContents(),want,'cartão em '+lang);
        const all=await q.evaluate(()=>AP31Text.ids.map(k=>AP31Text.t(k)));
        eq(all.filter((x,i)=>!x||x===undefined).length,0);
        if(lang==='es-MX')eq(all.filter(x=>/mando(s|\b)|la PS5|puls[aeo]|propia|joystick|añad/i.test(x)),[],'espanhol da América no editor');
        if(!lang.startsWith('pt'))eq(all.filter(x=>/[ãõ]|ção\b|\bvocê\b/i.test(x)),[],'sobrou português em '+lang);
        await q.context().close();
    }
    /* em árabe, a frase em inglês fica isolada: sem isso, o "?" e o "." do fim pulam para o começo */
    reset();const ar=await open(1540,700,'ar');
    eq(await ar.evaluate(()=>[L('Qual controle?'),L('Pronto! {0} é o J{1}.','X',2)]),['\u2066Which controller?\u2069','\u2066Done! X is J2.\u2069']);
    await ar.context().close();
    /* todo texto novo tem as três línguas e as mesmas lacunas */
    const p=await open();
    const wrong=await p.evaluate(()=>NEW.filter(r=>r.length!==3||r.some(x=>!x)||r.some(x=>String(x.match(/\{\d\}/g)||"")!==String(r[0].match(/\{\d\}/g)||""))));
    eq(wrong,[]);await p.context().close();
    console.log('OK textos novos em português, inglês e espanhol; nos outros idiomas, em inglês');
}

/* a página de teste sem PS5, em um arquivo só: sem o que depende do PS5, e sem coluna vazia */
async function offline(){
    const c=await browser.newContext({viewport:{width:1280,height:800},locale:'pt-BR'}),p=await c.newPage();
    p.on('pageerror',e=>errors.push(e.message));
    await p.goto('file://'+join(process.cwd(),'build/Teste-local.html'));await delay(900);
    eq(await p.title(),'AnyPad v4 · PS5');
    eq(await p.locator('nav button').evaluateAll(a=>a.filter(x=>x.checkVisibility()).map(x=>x.textContent.trim())),['Controles','Precisão','Sistema']);
    await p.locator('nav button',{hasText:'Precisão'}).click();await delay(300);
    ok(await p.locator('#measures').evaluate(e=>e.open),'medidas abertas: não há mais nada ao lado');
    await p.locator('nav button',{hasText:'Sistema'}).click();await delay(300);
    eq(await visible(p,'#t-sys button.b'),['dgmake'],'sem botões que dependem do PS5');
    await c.close();
    console.log('OK página de teste sem PS5');
}

/* o navegador do PS5 é mais antigo que o deste PC: nada que ele possa não conhecer */
async function old(){
    const src=['index.html','perfis.js','perfis.css'].map(f=>readFileSync(join('web',f),'utf8')).join('\n'),
        sample=src.replace(/"[^"\n]*"/g,'""');                  /* fora dos textos */
    eq([':has(',':where(','color-mix(','@container','dvh','overflow:clip','.at(','.replaceAll(','.matchAll(','.flatMap(','Object.hasOwn','structuredClone','(?<'].filter(x=>sample.includes(x)),[]);
    eq((sample.match(/[\w)\]]\?\.[a-z(\[]|\?\?/g)||[]),[],'?. e ??');
    console.log('OK nada mais novo que o que a página já usava');
}

async function sizes(){
    const max={pads:2.2,conn:2.2,prec:4,ov:1.8,sys:2};
    for(const [name,w,h,ps5] of [['PS5',1540,700,true],['PC',1280,800,false],['celular',412,915,false],['pequeno',360,740,false]]){
        reset();S.pads=[pad(1,'DualShock 4',A)];S.paired=[{addr:A,vid:'054c',pid:'09cc',le:false,connected:true}];R={...shared,freeMask:14};
        const p=await open(w,h,'pt-BR',ps5),tall={};
        for(const t of ['pads','conn','prec','ov','sys']){
            await go(p,t);await delay(1100);
            const m=await fits(p);
            eq([m.wide,m.over,m.rows],[false,[],[]],name+', aba '+t+': nada passa da borda, etapas em uma linha');
            tall[t]=+m.tall.toFixed(2);
            if(t==='pads')eq(await p.locator('.a31-pick').evaluateAll(a=>new Set(a.map(x=>x.offsetTop)).size),1,name+': os três ajustes lado a lado');
            if(ps5&&t!=='prec')ok(m.tall<=1.1,name+', aba '+t+' cabe na tela do PS5');
            ok(m.tall<=max[t]*(w<960?1.2:1),name+', aba '+t+' cabe em '+max[t]+' telas: '+m.tall.toFixed(2));
        }
        console.log('OK '+name+' '+w+'x'+h+', altura em telas: '+JSON.stringify(tall));
        await p.context().close();
    }
}

async function main(){
    reset();
    const server=createServer((q,r)=>{try{answer(q,r)}catch(e){r.writeHead(500);r.end(String(e))}});
    await new Promise(f=>server.listen(0,'127.0.0.1',f));
    base='http://127.0.0.1:'+server.address().port;
    const chrome=process.env.CHROMIUM||['/usr/bin/google-chrome','/usr/bin/chromium'].find(existsSync);
    browser=await chromium.launch({headless:true,executablePath:chrome,args:['--disable-dev-shm-usage']});
    const only=process.argv[2]||'all',parts={home,kinds,searches,overlay,precision,system};
    let failed=0;
    const part=async(name,f)=>{try{await f()}catch(e){++failed;console.log('FALHOU '+name+': '+e.message.split('\n').slice(0,16).join('\n   '))}};
    try{
        for(const [name,f] of Object.entries(parts))if(only==='all'||only===name){
            reset();const p=await open();await part(name,()=>f(p));await p.context().close();
        }
        if(only==='all'||only==='languages')await part('languages',languages);
        if(only==='all'||only==='offline')await part('offline',offline);
        if(only==='all'||only==='old')await part('old',old);
        if(only==='all'||only==='sizes')await part('sizes',sizes);
        if(only==='all'||only==='every')await part('every',every);
        await part('erros',async()=>eq(errors,[]));
        console.log((failed?'FALHAS: '+failed:'OK')+' '+checks+' verificações da página');
        process.exitCode=failed?1:0;
    }finally{await browser.close();server.closeAllConnections();server.close()}
}
main().catch(e=>{console.error(e,errors);process.exitCode=1});
