/* SPDX-License-Identifier: GPL-3.0-or-later
 * Uso: node test/local.cjs [serie.bt.raw [calibracao.bt]]
 * Não armazena eventos nem precisa conectar um controle.
 */
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const module31=new WebAssembly.Module(fs.readFileSync('local/controles.wasm'));
assert.deepEqual(WebAssembly.Module.imports(module31),[]);
const x=new WebAssembly.Instance(module31).exports;
const w=new Uint8Array(x.memory.buffer,x.input_buffer(),513);
const a=new Int32Array(x.memory.buffer,x.output_buffer(),40);
x.local_start();
const cfg=Buffer.alloc(70);
cfg[14]=1;cfg.writeUInt16LE(100,64);cfg.writeUInt16LE(20,66);cfg.writeUInt16LE(700,68);
const apply=()=>{w.set(cfg);return x.local_config()};
let us=100000;
assert.equal(apply(),1);
cfg[0]=3;cfg[1]=3;cfg[2]=cfg[3]=17;cfg[4]=19;cfg[11]=5;cfg[15+18]=16;
assert.equal(apply(),1);
const hit=(buttons,raw,lx=128,ly=128,step=20000)=>{
    us+=step;
    x.local_pad(buttons,raw,1,lx,ly,128,128,0,0,us);
    x.local_read(us);
    return a[20];
};
assert.equal(hit(0,2,255,0),0x8030);
assert.equal(a[33],255);assert.equal(a[34],0);
assert.equal(hit(0,0),0);
for(let i=1;i<=2;i++){
    assert.equal(hit(0,1),0);
    assert.equal(a[23],i);
    assert.equal(hit(0,0),0);
}
assert.equal(hit(0,4),65536);
assert.equal(a[22],1);assert.equal(a[23],0);
hit(0,0);
x.local_read(us+=121000);
assert.equal(a[20],0);
cfg[1]=10;
assert.equal(apply(),0);
cfg[1]=3;
cfg[12]=3;
assert.equal(apply(),0);
cfg[12]=0;
x.local_example(90,1,0,us);
x.local_read(us);
assert.equal(a[0],1);
assert.equal(a[9],89755);
x.local_action(2,us);
x.local_read(us);
assert.equal(a[3],1);
assert.equal(apply(),0);
for(let i=0;i<440;++i)x.local_example(0,1,0,us+=5000);
x.local_read(us);
assert.equal(a[3],2);assert.equal(a[24],0);
assert.deepEqual(Array.from(a.slice(6,9)),[-245,122,183]);
assert.equal(a[9],0);assert.equal(a[10],0);assert.equal(a[11],0);
x.local_read(us+=90000);assert.equal(a[0],0);
x.local_action(4,us);
x.local_read(us);
assert.deepEqual(Array.from(a.slice(6,9)),[0,0,0]);
assert.equal(a[2],0);
assert.equal(x.local_input(2,0,514,us),0);
assert.equal(x.local_input(2,0,-1,us),0);
const pkt=Buffer.alloc(78);
pkt[0]=49;pkt.writeInt16LE(8192,25);pkt.writeInt16LE(1024,17);
w.set(pkt);
assert.equal(x.local_input(2,0,78,us+=4000),1);
x.local_read(us);
assert.deepEqual(Array.from(a.slice(9,15)),[62500,0,0,0,1000,0]);
x.local_action(1,us);x.local_read(us);assert.equal(a[18],10000);
console.log('OK núcleo local, controles e sensores com o mesmo C');
if(process.argv[2]) {
    const data=fs.readFileSync(process.argv[2]);
    assert.equal(data.length%88,0);
    const feature=process.argv[3]?fs.readFileSync(process.argv[3]):null;
    for(const withFactory of feature?[false,true]:[false]) {
        x.local_start();
        if(withFactory) {
            w.set(feature);
            w[9]^=1;assert.equal(x.local_factory(2,0,feature.length),0);
            w.set(feature);
            assert.equal(x.local_factory(2,0,feature.length),1);
        }
        let total=0,peak=0,error=0;
        for(let i=0;i<data.length;i+=88){
            const t=Number(data.readBigUInt64LE(i));
            assert.equal(data.readUInt16LE(i+8),78);
            w.set(data.subarray(i+10,i+88));
            total+=x.local_input(2,0,78,t);
            x.local_read(t);
            assert.equal(a[0],1);
            for(const v of a.subarray(9,12)) peak=Math.max(peak,Math.abs(v));
            const q=Math.hypot(a[15],a[16],a[17],a[18])/10000;
            error=Math.max(error,Math.abs(q-1));
        }
        assert.equal(total,data.length/88);assert.equal(a[2],total);
        assert.ok(error<.00011);
        console.log(JSON.stringify({withFactory,total,peak_dps:peak/1000,error,auto:a[5]}));
    }
}
