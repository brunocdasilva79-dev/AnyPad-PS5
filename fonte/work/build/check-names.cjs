// The name and the address of the controller stand beside its drawing on the PS5's window: is any of them under L2 or
// L1, in any size of window, with long names too? usage (inside fonte/work): node build/check-names.cjs [photos folder]
const {chromium}=require("playwright"),fs=require("fs"),http=require("http"),path=require("path");
const out=process.argv[2];if(out)fs.mkdirSync(out,{recursive:true});
const html=fs.readFileSync("src/index.html"),type={webp:"image/webp",jpg:"image/jpeg",woff:"font/woff"};
const names=["DualShock 4","Generic HID","Switch Pro","8BitDo Pro 2","DualSense Wireless Controller","Xbox Wireless Controller","Nintendo Switch Pro Controller","Wireless Controller"];
const sizes=[[1540,700],[1500,700],[1510,720],[1536,730],[1560,760],[1540,761],[1280,620],[1280,720],[1280,800],[1366,768],[1440,900],[1600,900],[1920,1080],[1920,950],[1000,700],[820,1180],[390,844]];
const pad={slot:1,addr:"DD:DD:DD:DD:DD:DD",profile:"",vid:"054c",pid:"09cc",lx:128,ly:128,rx:128,ry:128,l2:0,r2:0,buttons:[],battery:100,charging:true};
const answers={state:{version:"v2",running:true,bluetooth:"ok",pairing:0,pads:[pad],paired:[]},testmode:{on:false}};
function measure(){
  const c=document.querySelector(".pad"),box=q=>c.querySelector(q).getBoundingClientRect(),g=box(".gpw");
  const rtl=getComputedStyle(document.documentElement).direction==="rtl";
  // the left outline in the plan of fonte/arte/forma.py, 1000 wide: L2, then L1, then the body
  const edge=y=>{const u=(y-g.top)/g.width*1000-75;return u<-55?170:u<90?123+Math.max(0,-u-10)*.9:u<150?103:Math.max(2,103-(u-118)*.5)};
  let free=1e9;
  for(const q of [".name",".meta"]){
    const r=document.createRange();r.selectNodeContents(c.querySelector(q));
    for(const x of r.getClientRects())for(const y of [x.top+4,(x.top+x.bottom)/2,x.bottom-4])if(y>=g.top){
      const e=edge(y)/1000*g.width;free=Math.min(free,rtl?x.left-(g.right-e):g.left+e-x.right);
    }
  }
  return {free:Math.round(free),wide:document.documentElement.scrollWidth-innerWidth};
}
(async()=>{
  const srv=http.createServer((q,r)=>{
    const f=q.url.split("?")[0],file=f.startsWith("/visual/")?"src"+f:f.startsWith("/idiomas/")?"build/lang/"+path.basename(f):"";
    if(f==="/"||file){r.writeHead(200,{"Content-Type":type[f.split(".").pop()]||(file?"text/javascript":"text/html")+"; charset=utf-8"});return r.end(file?fs.readFileSync(file):html)}
    r.writeHead(200,{"Content-Type":"application/json"});r.end(JSON.stringify(answers[f.split("/").pop()]||{ok:1}));
  });
  await new Promise(r=>srv.listen(0,"127.0.0.1",r));
  const exe=process.env.CHROMIUM||(fs.existsSync("/usr/bin/chromium")?"/usr/bin/chromium":undefined);
  const b=await chromium.launch({...(exe?{executablePath:exe}:{}),args:["--no-sandbox"]});
  let bad=0,least=1e9;
  try{
    for(const [width,height] of sizes)for(const locale of ["pt-BR","ar"]){
      const ctx=await b.newContext({viewport:{width,height},locale}),pg=await ctx.newPage();
      await pg.goto("http://127.0.0.1:"+srv.address().port+"/");
      for(const n of names){
        pad.profile=n;
        await pg.waitForFunction(n=>{const e=document.querySelector(".pad .name");return e&&e.textContent===n},n);
        await pg.waitForTimeout(80);
        const m=await pg.evaluate(measure);least=Math.min(least,m.free);
        if(m.free<2||m.wide>0){bad++;console.log("wrong:",width+"x"+height,locale,n,JSON.stringify(m))}
        if(out&&locale==="pt-BR"&&n===names[4])await pg.screenshot({path:path.join(out,width+"x"+height+".png")});
      }
      await ctx.close();
    }
  }finally{await b.close();srv.close()}
  console.log(bad?bad+" wrong":names.length+" names, "+sizes.length+" windows: none under the drawing (the nearest, "+least+" px)");
  process.exitCode=bad?1:0;
})().catch(e=>{console.error(e);process.exitCode=1});
