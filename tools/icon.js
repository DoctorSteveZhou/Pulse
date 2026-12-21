// Optional asset generator. node tools/icon.js, no third-party packages.
const { deflateSync } = require('node:zlib');
const fs = require('node:fs');
const path = require('node:path');
const be = n => {const a=Buffer.alloc(4);a.writeUInt32BE(n>>>0);return a;};
function chunk(id,data){
  const payload=Buffer.concat([Buffer.from(id),data]);
  let v=0xffffffff;
  for(const x of payload){
    v ^= x;
    for(let i=0;i<8;i++) v=(v>>>1)^((v&1)?0xedb88320:0);
  }
  return Buffer.concat([be(data.length),payload,be(~v)]);
}
const sat = x=>Math.max(0,Math.min(x,1));
const mix = (a,b,t)=>a.map((v,i)=>v+(b[i]-v)*sat(t));
const trace = [[.143,.555],[.285,.555],[.421,.25],[.575,.744],[.704,.457],[.857,.457]];
function dist(x,y){
  let d=10;
  for(let i=1;i<trace.length;i++){
    const [u,v]=trace[i-1], a=trace[i][0]-u, b=trace[i][1]-v;
    const t=sat(((x-u)*a+(y-v)*b)/(a*a+b*b));
    d=Math.min(d,Math.hypot(x-u-t*a,y-v-t*b));
  }
  return d;
}
function png(n){
  const bytes=Buffer.alloc(n*(n*4+1));
  let p=0;
  for(let j=0;j<n;j++){
    bytes[p++]=0;
    for(let i=0;i<n;i++){
      const x=(i+.5)/n,y=(j+.5)/n;
      const ex=Math.abs(x-.5)-.20,ey=Math.abs(y-.5)-.20;
      const edge=(Math.max(0,ex)**2.4+Math.max(0,ey)**2.4)**(1/2.4)+Math.min(0,Math.max(ex,ey))-.282;
      const d=dist(x,y);
      const signal=[255,255,255];
      let c=mix([77,178,255],[3,86,227],.18*x+.9*y);
      c=mix(c,signal,.5*sat(1+(edge+.009)*n)*(1-y));
      c=mix(c,signal,sat(.5+(Math.max(.049,.94/n)-d)*n));
      for(const v of c) bytes[p++]=Math.round(v);
      bytes[p++]=Math.round(sat(.5-edge*n)*255);
    }
  }
  return Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),
    chunk('IHDR',Buffer.concat([be(n),be(n),Buffer.from([8,6,0,0,0])])),
    chunk('IDAT',deflateSync(bytes,{level:9})),chunk('IEND',Buffer.alloc(0))]);
}
const sizes=[16,20,24,32,40,48,64,128];
const head=Buffer.alloc(6+sizes.length*16);
head.writeUInt16LE(1,2);
head.writeUInt16LE(sizes.length,4);
let offset=head.length;
const parts=sizes.map((n,i)=>{
  const data=png(n), p=6+16*i;
  head[p]=head[p+1]=n;
  head.writeUInt16LE(1,p+4);head.writeUInt16LE(32,p+6);
  head.writeUInt32LE(data.length,p+8);head.writeUInt32LE(offset,p+12);
  offset+=data.length;return data;
});
fs.writeFileSync(path.resolve(__dirname,'../assets/Pulse.ico'),Buffer.concat([head,...parts]));
if(process.argv.includes('--preview'))fs.writeFileSync(path.resolve(__dirname,'../build/icon.png'),parts.at(-1));
