/* SPDX-License-Identifier: GPL-3.0-or-later
 * Testa com Chromium o servidor HTTP do próprio ELF, limitado a localhost.
 * Executar em fonte/controle31. Requer Node 20+ e Playwright no NODE_PATH.
 */
'use strict';
const {chromium}=require('playwright');
const {mkdtempSync,rmSync,existsSync}=require('node:fs');
const {tmpdir}=require('node:os');
const {join,resolve}=require('node:path');
const {pathToFileURL}=require('node:url');
const {spawn}=require('node:child_process');
const {once}=require('node:events');
const {createServer}=require('node:net');
const {setTimeout:delay}=require('node:timers/promises');
const assert=require('node:assert/strict');
const errors=[];
let checks=0,base,server,browser;
function ok(condition,label) {assert.ok(condition,label);++checks}
function eq(a,b,label){assert.deepEqual(a,b,label);++checks}
async function until(read,label,ms=4500) {
    const end=Date.now()+ms;
    while (Date.now()<end) {
        const result=await read();
        if (result){++checks;return result}
        await delay(25);
    }
    throw Error('Tempo esgotado em '+label);
}
function send(command) {server.stdin.write(command+'\n')}
async function connect(dir) {
    const portTest=createServer();
    portTest.listen(0,'127.0.0.1');
    await once(portTest,'listening');
    const port=portTest.address().port;
    portTest.close();
    await once(portTest,'close');
    base='http://127.0.0.1:'+port;
    server=spawn('build/server',[dir,String(port)],{stdio:['pipe','pipe','inherit']});
    const [hello]=await Promise.race([once(server.stdout,'data'),
        once(server,'exit').then(()=>[Buffer.from('Falha do servidor')])]);
    eq(String(hello).trim(),base+'/','servidor local');
}
async function open(w=1280,h=800,lang='pt-BR',scheme='dark',offline=false) {
    const p=await browser.newPage({viewport:{width:w,height:h},locale:lang,colorScheme:scheme});
    p.setDefaultTimeout(4500);
    p.on('pageerror',e=>errors.push([lang,e.message]));
    p.on('response',r=>{if(r.status()>=400&&!r.url().endsWith('favicon.ico'))errors.push([lang,r.url(),r.status()])});
    p.on('request',r=>{
        if(offline&&!r.url().startsWith('file:')&&!r.url().startsWith('data:')) errors.push(['externo',r.url()]);
        if(!offline&&r.url().startsWith('http')&&!r.url().startsWith(base+'/'))errors.push(['externo',r.url()]);
    });
    p.on('dialog',d=>d.accept());
    await p.goto(offline?pathToFileURL(resolve('build/Teste-local.html')).href:base);
    await p.waitForSelector(offline?'#a31-try':'#pads .a31-shortcuts');
    await p.evaluate(()=>document.fonts.ready);
    return p;
}
const key=s=>'#a31-'+s;
const card=(s,area)=>'#pads .pad[data-p="'+s+'"] [data-area="'+area+'"]';
const click=(p,name)=>p.click(key(name));
const textAt=(p,id)=>p.locator(key(id)).innerText();
const hasText=(p,id,part)=>until(async()=>(await textAt(p,id)).includes(part),id+' contém '+part);
const area=(p,id)=>p.click('#a31-sections [data-area="'+id+'"]');
const mode=(p,n)=>p.click('#a31-modes [data-value="'+n+'"]');
const profile=(slot=3)=>fetch(base+'/api/perfil?slot='+slot).then(r=>r.json());
const expectField=(slot,field,value)=>until(async()=>(await profile(slot))[field]===value,field+'='+value);
const select=(p,id,n)=>p.selectOption(key(id),String(n));
async function save(p,offline=false){
    ok(await p.isEnabled(key('save')),'salvar está disponível');
    await click(p,'save');
    await hasText(p,'note',offline?'Salvo só nesta prévia':'Salvo neste controle');
    ok(await p.isDisabled(key('save')),'sem alterações pendentes');
}
async function press(mask,x=128,y=128){
    send('arc '+mask+' '+x+' '+y);
    await until(async()=>{const r=await profile();return r.raw===mask&&r.axes[0]===x&&r.axes[1]===y},'B'+mask);
}
async function tap(mask){
    await press(mask);await press(0);
}
async function http(){
    const s=await profile(), rev=s.rev;
    eq(s.available,65535,'16 botões físicos');
    eq(s.config.length,140);
    const url=base+'/api/perfil?slot=3&sid='+s.sid+'&rev='+rev+'&do=defaults';
    const r=await fetch(url,{method:'POST'});
    ok(!r.ok||!(await r.json()).ok,'POST sem X-AnyPad deve falhar');
    eq((await profile()).rev,rev);
    eq((await (await fetch(url)).json()).error,'request');
    for(const path of ['perfis.js','perfis-text.js','perfis.css']) {
        const r=await fetch(base+'/'+path);
        eq(r.status,200);
        eq(r.headers.get('content-encoding'),'gzip');
        ok((await r.text()).length>1000);
    }
}
async function home(p){
    await p.click(card(4,'home'));
    await hasText(p,'keys','L3 + R3');
    await mode(p,3);
    await click(p,'record');
    await p.waitForSelector('#a31-listening');
    eq((await profile()).test,1);
    await tap(1);await tap(1);await tap(4);
    await until(async()=>await p.locator('.a31-chip').count()===3,'captura de uma sequência com repetição');
    eq(await p.locator('.a31-chip').allTextContents(),['B1','B1','B3']);
    await click(p,'finish');
    await save(p);
    const c=await profile();
    eq(c.config.slice(0,10),'0303111113');
    await tap(1);await tap(1);await tap(4);
    await expectField(3,'hits',c.hits+1);
    await hasText(p,'badge','Home acionado');
    send('status');
    const [v]=await once(server.stdout,'data');
    ok(String(v).includes('vpad=0 test=1'),'captura e teste não navegam no PS5');
    await click(p,'record');
    await p.waitForSelector('#a31-cancel');
    await tap(16);
    await click(p,'cancel');
    eq(await p.locator('.a31-chip').allTextContents(),['B1','B1','B3']);
    await click(p,'test');await expectField(3,'test',0);
    await p.reload();
    await p.click(card(4,'home'));await p.waitForSelector('#a31-clear');
    eq(await p.locator('.a31-chip').allTextContents(),['B1','B1','B3']);
    await mode(p,2);
    await click(p,'record');await p.waitForSelector('#a31-cancel');
    await tap(10);
    await until(async()=>await p.locator('.a31-chip').count()===2,'combo');
    eq(await p.locator('.a31-chip').allTextContents(),['B2','B4']);
    await click(p,'finish');
    await click(p,'hold');
    await hasText(p,'durationHint','1,5');
    await save(p);
    await mode(p,1);await select(p,'key',30);await click(p,'add');
    await save(p);
    eq((await profile()).config.slice(0,6),'01011e');
    await click(p,'back');await expectField(3,'test',0);
    console.log('OK Home, gravação, repetição, combinação, cancelamento e troca de modo');
}

async function arcade(p){
    await p.click(card(4,'arcade'));
    await p.waitForSelector('#a31-detect');
    eq(await p.locator('.a31-raw-key').count(),16);
    await select(p,'stick',5);
    await click(p,'detect');
    await hasText(p,'detect','Cancelar');
    await tap(32);
    await until(async()=>(await p.inputValue(key('from')))==='22','identificação do B6');
    await select(p,'to',16);
    await hasText(p,'rules','B6');
    send('fail 1');
    await click(p,'save');
    await hasText(p,'note','Não foi possível salvar');
    eq((await profile()).config.slice(22,24),'00','falha de gravação não muda o controle');
    send('fail 0');
    await save(p);
    await press(32,255,0);
    await hasText(p,'output','□');
    await hasText(p,'output','↑');
    await hasText(p,'output','→');
    eq((await profile()).mapped,0x8030);
    await press(0);
    await p.locator('[data-raw="13"]').click();
    await hasText(p,'conflict','Home');
    await p.locator('.a31-rule .a31-remove').click();
    eq(await p.locator('.a31-rule').count(),0);
    await click(p,'undo');
    eq(await p.locator('.a31-rule').count(),1);
    await click(p,'back');await expectField(3,'test',0);
    const old=await profile();
    await p.click(card(4,'home'));
    await mode(p,2);
    await click(p,'record');
    await p.waitForSelector('#a31-listening');
    send('remove');
    await expectField(3,'active',0);
    await until(async()=>/controle (saiu|mudou)/i.test(await p.innerText('#t-perfil')),'desconexão no meio da leitura');
    send('add');await expectField(3,'active',1);
    const current=await profile();
    ok(current.sid!==old.sid,'sessão nova ao reconectar');
    eq(current.config,old.config,'regra salva ainda presente');
    eq(current.test,0,'teste desligado');
    await p.locator('.a31-alert button').first().click();
    await p.click(card(4,'arcade'));
    await hasText(p,'rules','B6');
    await click(p,'reset');
    await hasText(p,'note','Salvo neste controle');
    eq(await p.locator('.a31-rule').count(),0);
    await click(p,'back');
    console.log('OK Arcade, identificação, erros de disco, reconexão e restauração');
}
async function mappingWizard(p){
    await p.click(card(4,'arcade'));await click(p,'eight');
    await p.waitForSelector('#a31-guideText');
    await tap(1);await tap(2);await tap(4);
    await until(async()=>await p.locator('.a31-cell.done').count()===3,'três posições');
    await tap(4);
    await hasText(p,'note','já usou');
    await click(p,'previous');
    eq(await p.locator('.a31-cell.done').count(),2);
    await click(p,'skip');
    await tap(8);await tap(16);await tap(32);await tap(64);await tap(128);
    await until(async()=>await p.locator('.a31-rule').count()===7,'assistente de oito botões');
    await save(p);
    const prior=(await profile()).config;
    const m=Buffer.from(prior,'hex');
    eq(Array.from(m.subarray(32,40)),[16,13,0,11,15,14,10,9]);
    await click(p,'arrows');await p.waitForSelector('#a31-guideText');
    await tap(256);await tap(512);
    await click(p,'abort');
    eq((await profile()).config,prior);
    ok(await p.isDisabled(key('save')));
    await click(p,'arrows');await p.waitForSelector('#a31-guideText');
    for(const mask of [256,512,1024,2048])await tap(mask);
    await until(async()=>await p.inputValue(key('leverFrom'))==='1','entrada de botão');
    await save(p);
    const arr=Buffer.from((await profile()).config,'hex');
    eq(arr[11],0x12);
    eq(Array.from(arr.subarray(40,44)),[5,6,7,8]);
    await press(256|1024,0,0);
    eq((await profile()).mapped,0,'cima e baixo em uma placa sem alavanca');
    await press(256|512,0,0);
    eq((await profile()).mapped,0x30);
    await press(0);
    await click(p,'reset');await hasText(p,'note','Salvo neste controle');
    await click(p,'back');await expectField(3,'test',0);
    console.log('OK assistente de 8 botões, pular, repetir, desfazer, cancelar, diagonais e opostos');
}

async function noHome(p){
    /* Controle oficial: tem o botão, a página não oferece nada a mais. */
    await p.click(card(1,'home'));
    await hasText(p,'keys','Home nativo');
    eq(await p.locator('#a31-ready button').count(),0);
    await click(p,'back');
    await p.click(card(4,'home'));
    await hasText(p,'keys','SELECT + START');
    await hasText(p,'keys','1 segundo');
    await hasText(p,'keys','L3 + R3');
    eq(await p.locator('#a31-ready button').count(),3);
    const now=await profile(),bit=v=>1<<now.binds.indexOf(v);
    eq(now.hold,9);
    await press(bit(1)|bit(8));
    await expectField(3,'hits',now.hits+1);
    await hasText(p,'badge','Home acionado');
    await press(0);
    const ready=n=>p.locator('#a31-ready button').nth(n).click();
    await ready(0);
    eq(await p.locator('.a31-chip').allTextContents(),['Create','Options']);
    eq(await p.locator('#a31-modes [data-value="2"]').getAttribute('aria-pressed'),'true');
    await save(p);
    eq((await profile()).config.slice(0,8),'02020003');
    await press(bit(1)|bit(8));
    await expectField(3,'home',1);
    await press(0);
    await mode(p,0);
    await hasText(p,'keys','SELECT + START');
    await ready(1);
    eq(await p.locator('.a31-chip').allTextContents(),['L1','R1','L1','R1','Options'],'placa sem direcional reconhecido');
    await save(p);
    eq((await profile()).config.slice(0,14),'03050a0b0a0b03');
    await area(p,'arcade');
    await select(p,'stick',2);
    await area(p,'home');
    await mode(p,0);
    await ready(1);
    eq(await p.locator('.a31-chip').allTextContents(),['↓','↑','↓','↑','Options'],'alavanca vira direcional');
    await save(p);
    const old=(await profile()).hits;
    for(const y of [255,0,255,0]){await press(0,128,y);await press(0)}
    await tap(bit(8));
    await expectField(3,'hits',old+1);
    await mode(p,0);
    await ready(2);
    await p.waitForSelector('#a31-listening');
    eq((await profile()).test,1);
    await tap(1);await tap(2);
    await until(async()=>await p.locator('.a31-chip').count()===2,'gravação pelo atalho pronto');
    await click(p,'finish');
    eq(await p.locator('.a31-chip').allTextContents(),['B1','B2']);
    await save(p);
    eq((await profile()).config.slice(0,8),'03021112');
    await click(p,'reset');await hasText(p,'note','Salvo neste controle');
    await hasText(p,'keys','SELECT + START');
    /* O modo touchpad 2 usa a mesma combinação. A página muda sozinha. */
    const touchpad=v=>fetch(base+'/api/touchpad?mode='+v,{method:'POST',headers:{'X-AnyPad':'1'}});
    await touchpad(2);
    await hasText(p,'keys','touchpad já usa');
    eq(await p.locator('#a31-ready button').count(),2,'sem oferecer a combinação ocupada');
    await touchpad(0);
    await until(async()=>await p.locator('#a31-ready button').count()===3,'combinação livre de novo');
    await click(p,'back');await expectField(3,'test',0);
    console.log('OK controle sem Home, atalho automático e os três atalhos prontos');
}

async function sides(p){
    /* Alavanca comum: a página explica e muda sozinha ao reconhecê-la.
     * Os passos anteriores já a moveram, então começar uma conexão nova. */
    send('remove');await expectField(3,'active',0);
    send('add');await expectField(3,'active',1);
    await p.waitForSelector(card(4,'arcade'));
    await p.click(card(4,'arcade'));
    await hasText(p,'leverHint','4 vezes');
    eq(await p.locator('#a31-seats').count(),0,'placa de um lado não mostra a contagem');
    const now=await profile();
    eq([now.arcade,now.seats],[0,1]);
    for(const [x,y] of [[0,128],[255,128],[128,0],[128,255]]){await press(0,x,y);await press(0)}
    await expectField(3,'arcade',1);
    await hasText(p,'leverHint','reconhecida');
    await press(0,0,128);
    await hasText(p,'output','←');
    await press(0);
    await click(p,'back');await expectField(3,'test',0);
    /* Dois lados no mesmo cabo. */
    send('board');
    await expectField(2,'active',1);
    const one=await profile(2);
    eq([one.seats,one.sub,one.arcade],[2,0,0]);
    eq((await profile(1)).active,0,'o outro lado não ocupa vaga parado');
    await p.waitForSelector(card(3,'arcade'));
    await p.click(card(3,'arcade'));
    await hasText(p,'seats','2 lados');
    ok((await p.innerText('.a31-identity .meta')).includes('lado 1'));
    send('side 2 1 128');await p.waitForTimeout(60);send('side 2 0 128');
    await expectField(1,'active',1);
    eq((await profile(1)).sub,1);
    await click(p,'back');
    await p.waitForSelector(card(2,'arcade'));
    await p.click(card(2,'arcade'));
    await hasText(p,'seats','2 lados');
    ok((await p.innerText('.a31-identity .meta')).includes('lado 2'));
    send('side 2 2 128');
    await hasText(p,'input','B2');
    send('side 2 0 128');
    await click(p,'back');
    send('unplug');
    await expectField(2,'active',0);await expectField(1,'active',0);
    console.log('OK alavanca reconhecida pelo movimento e placa de dois lados');
}

async function gyro(p){
    send('motion 1');
    await p.click(card(1,'gyro'));
    await hasText(p,'badge','DualShock');
    await hasText(p,'rate0','°/s');
    ok(!(await p.isDisabled(key('calibrate'))));
    await click(p,'calibrate');
    await hasText(p,'calMsg','mexeu');
    await hasText(p,'note','mexeu');
    await p.focus(key('gain'));await p.keyboard.press('ArrowRight');
    await hasText(p,'gainValue','101%');
    ok(await p.isDisabled(key('center')));
    await click(p,'invert1');
    await save(p);
    eq((await profile(0)).config.slice(26,28),'02');
    send('motion 0');await delay(140);
    await click(p,'calibrate');await p.waitForSelector('#a31-progress');
    ok(await p.isDisabled(key('reset')),'sem gravação simultânea');
    ok(await p.locator(key('edit')).evaluate(n=>n.hasAttribute('inert')));
    await hasText(p,'note','Calibração salva');
    await hasText(p,'calMsg','Calibração salva');
    eq(await p.isChecked(key('auto')),false);
    const settled=await profile(0);
    eq(settled.bias,[-244,122,183]);
    await click(p,'center');
    await hasText(p,'note','centralizada');
    await click(p,'zero');await hasText(p,'note','Salvo neste controle');
    eq((await profile(0)).bias,[0,0,0]);
    send('motion -1');
    await expectField(0,'sensor',0);
    await hasText(p,'badge','Sem dados');
    ok(await p.isDisabled(key('calibrate')));
    await select(p,'mode',1);
    ok(!await p.isVisible('#a31-settings'));
    await save(p);
    send('motion 1');
    await delay(160);eq((await profile(0)).sensor,0);
    await select(p,'mode',0);await save(p);
    await hasText(p,'badge','DualShock');
    await click(p,'back');
    console.log('OK giroscópio, movimento durante calibração, persistência e interrupção de sinal');
}
async function competing(p){
    const b=await open(412,820,'pt-BR','light');
    try{
        for(const pg of [p,b]){
            await pg.click(card(4,'home'));
            await mode(pg,1);
            await select(pg,'key',pg===p?18:22);
            await click(pg,'add');
        }
        await save(b);
        await p.waitForSelector('#a31-reload');
        ok((await p.innerText('#t-perfil')).includes('outra tela'));
        await click(p,'reload');
        await hasText(p,'keys','B6');
        eq((await profile()).config.slice(0,6),'010116');
        await click(p,'back');
        console.log('OK duas telas ajustando o mesmo controle');
    }finally{await b.close()}
}

async function offlineDemo(){
    const p=await open(1280,820,'pt-BR','dark',true);
    await click(p,'try');
    await hasText(p,'unadjusted','°/s');
    await click(p,'demoMotion');
    await until(async()=>Math.abs(parseFloat((await textAt(p,'rate0')).replace(',','.')))>8,'simulação de giro');
    await click(p,'demoMotion');
    await area(p,'home');await mode(p,1);
    await select(p,'key',14);await click(p,'add');
    await save(p,true);
    await click(p,'demoPress');
    await hasText(p,'badge','Home acionado');
    await area(p,'arcade');
    await select(p,'from',17);await select(p,'to',16);
    await save(p,true);
    await click(p,'demoPress');
    await hasText(p,'output','□');
    await click(p,'back');
    await p.close();
    console.log('OK HTML autônomo, movimento simulado e troca de botões');
}

async function offlineInput(){
    const p=await open(414,810,'pt-BR','light',true);
    await p.addInitScript(()=>{
        const hid=new EventTarget(),d=new EventTarget();
        window.access={opened:0,closed:0,read:0,write:0,ask:0};
        let timer;
        const report=new Uint8Array(77),dv=new DataView(report.buffer);
        dv.setInt16(16,1024,true);
        dv.setInt16(24,8192,true);
        const send=()=>{
            const r=new Event('inputreport');
            dv.setUint32(28,Math.round(performance.now()*3000),true);
            Object.assign(r,{device:d,data:dv,reportId:0x31});
            d.dispatchEvent(r);
        };
        Object.assign(d,{
            vendorId:0x054c,productId:0x0ce6,opened:false,
            open:async()=>{d.opened=true;access.opened++;timer=setInterval(send,6)},
            close:async()=>{d.opened=false;access.closed++;clearInterval(timer)},
            receiveFeatureReport:async id=>{if(id===5)access.read++;return new DataView(new ArrayBuffer(8))},
            sendReport:async()=>{access.write++},sendFeatureReport:async()=>{access.write++}
        });
        window.disconnect31=()=>{
            const e=new Event('disconnect');
            e.device=d;hid.dispatchEvent(e);
        };
        hid.requestDevice=async({filters})=>{access.ask++;return filters.length?[d]:[]};
        Object.defineProperty(navigator,'hid',{value:hid});
        const g={id:'Controle local',index:0,buttons:Array.from({length:18},()=>({pressed:false,value:0})),
            mapping:'standard',axes:[0,0,0,0],connected:true,timestamp:1};
        window.press31=(n,value)=>{g.buttons[n].pressed=!!value;g.buttons[n].value=+value;g.timestamp++};
        Object.defineProperty(navigator,'getGamepads',{value:()=>[g]});
    });
    await p.reload();
    await click(p,'try');await p.waitForSelector('#a31-readGyro');
    eq(await p.evaluate(()=>access.ask),0,'sem pedido de acesso automático');
    await click(p,'readGyro');
    await hasText(p,'rate0','62,5');
    eq(await p.evaluate(()=>({...access})),{opened:1,closed:0,ask:1,read:1,write:0});
    ok(!(await p.isVisible(key('demoMotion'))),'simulação desativada');
    await click(p,'invert0');await save(p,true);
    await hasText(p,'rate0','-62,5');
    await hasText(p,'unadjusted','62,50');
    await p.evaluate(()=>window.disconnect31());
    await hasText(p,'badge','Sem dados');
    await hasText(p,'deviceHint','não conseguiu');
    eq(await p.evaluate(()=>access.closed),1);
    await click(p,'readGyro');await hasText(p,'readGyro','Ler controle');
    await click(p,'readGyro');await hasText(p,'rate0','-62,5');
    await area(p,'home');await p.waitForSelector('#a31-pcPad');
    eq(await p.evaluate(()=>access.closed),2);
    eq(await p.evaluate(()=>access.write),0);
    await select(p,'pcPad',0);
    await p.evaluate(()=>window.press31(0,true));
    await hasText(p,'input','✕');
    await hasText(p,'input','B1');
    await p.evaluate(()=>window.press31(0,false));
    await hasText(p,'input','—');
    await mode(p,1);await click(p,'record');await p.waitForSelector('#a31-listening');
    await p.evaluate(()=>window.press31(3,true));await hasText(p,'keys','B4');
    await p.evaluate(()=>window.press31(3,false));await delay(120);
    await save(p,true);
    await p.evaluate(()=>window.press31(3,true));await hasText(p,'output','PS');
    await p.evaluate(()=>window.press31(3,false));
    await click(p,'back');await p.close();
    console.log('OK WebHID e Gamepad simulados. Sem acesso automático ou envio de comandos');
}

async function main(){
    const dir=mkdtempSync(join(tmpdir(),'anypad-browser-'));
    try{
        await connect(dir);
        const chrome=process.env.CHROMIUM||['/usr/bin/google-chrome','/usr/bin/chromium'].find(existsSync);
        browser=await chromium.launch({headless:true,executablePath:chrome,args:['--disable-dev-shm-usage']});
        const test=process.argv[2]||'all';
        if(test==='all'||test==='flow'){
            await http();
            const p=await open();
            console.log('Bancada', (await (await fetch(base+'/api/state')).json()).bluetooth);
            await home(p);
            await arcade(p);
            await mappingWizard(p);
            await noHome(p);
            await sides(p);
            await gyro(p);
            await competing(p);
            await p.close();
        }
        if(test==='all'||test==='offline'){
            await offlineDemo();await offlineInput();
        }
        eq(errors,[]);
        console.log('OK '+checks+' verificações do painel');
    }finally{
        if(browser)await browser.close();
        if(server&&server.exitCode===null){
            const exit=once(server,'exit');
            send('quit');
            const force=setTimeout(()=>server.kill(),2500);
            await exit;clearTimeout(force);
        }
        rmSync(dir,{recursive:true,force:true});
    }
}
main().catch(e=>{console.error(e,errors);process.exitCode=1});
