// Shared by the desktop compatibility check and the on-board JS runtime.
function orbitDevice(paint, draw) {
  "use strict";
  const state = {};
  let path, circle, color, ink;
  function parse(value) {
    const name = String(value).toLowerCase();
    if (name === "white") return 0xffffff;
    if (name === "black") return 0;
    if (/^#[\da-f]{6}$/.test(name)) return parseInt(name.slice(1), 16);
    if (/^#[\da-f]{3}$/.test(name)) return parseInt(name.slice(1).split("").map(c=>c+c).join(""),16);
    const match = /^hsl\(\s*([+.\d-]+)\s*,\s*([\d.]+)%\s*,\s*([\d.]+)%\s*\)$/.exec(name);
    if (!match) throw Error("Use hex or hsl() colors on a display.");
    const h = ((+match[1] % 360) + 360) % 360, s = +match[2]/100, l = +match[3]/100;
    const a = s * Math.min(l,1-l);
    const channel = n => {
      const k = (n+h/30)%12;
      return Math.round(255*(l-a*Math.max(-1,Math.min(k-3,9-k,1))));
    };
    return (channel(0)<<16) | (channel(8)<<8) | channel(4);
  }
  let marks;
  function mark(kind,x,y,u,v,rgb,text) {
    if (++marks > 1400) throw Error("Too many drawing commands for the display.");
    paint(kind,x,y,u,v,rgb,ctx.globalAlpha,ctx.globalCompositeOperation==="lighter",text);
  }
  const ctx = Object.seal({
    get fillStyle(){return color.name;},
    set fillStyle(v){if(typeof v!=="string" || v!==color.name)color={name:v,rgb:parse(v)};},
    get strokeStyle(){return ink.name;},
    set strokeStyle(v){if(typeof v!=="string" || v!==ink.name)ink={name:v,rgb:parse(v)};},
    lineWidth:1, globalAlpha:1, globalCompositeOperation:"source-over", textAlign:"start", font:"10px sans-serif",
    clearRect(x,y,w,h){mark(0,x,y,w,h,0);},
    fillRect(x,y,w,h){mark(1,x,y,w,h,color.rgb);},
    beginPath(){path=[];circle=null;},
    moveTo(x,y){path.push([x,y,true]);},
    lineTo(x,y){path.push([x,y,false]);},
    closePath(){if(path.length) this.lineTo(...path[0].slice(0,2));},
    arc(x,y,r,start,end,ccw=false){
      if(Math.abs(end-start)>=Math.PI*2-0.00001 && !path.length) {
        circle=[x,y,r];return;
      }
      let span=end-start;
      if(ccw && span>0) span-=Math.PI*2;
      if(!ccw && span<0) span+=Math.PI*2;
      const n=Math.min(72,Math.max(2,Math.ceil(Math.abs(span)*Math.abs(r)/4)));
      for(let i=0;i<=n;i++){
        const a=start+span*i/n;
        this.lineTo(x+r*Math.cos(a),y+r*Math.sin(a));
      }
    },
    fill(){
      if(!circle || path.length) throw Error("Only circular paths can be filled on a display.");
      mark(2,...circle,0,color.rgb);
    },
    stroke(){
      if(circle)mark(3,...circle,this.lineWidth,ink.rgb);
      for(let i=1;i<path.length;i++) if(!path[i][2])
        mark(4,path[i-1][0],path[i-1][1],path[i][0],path[i][1],ink.rgb,this.lineWidth);
    },
    fillText(text,x,y){
      const size = /([\d.]+)px/.exec(this.font);
      if (!size) throw Error("Use a font size in pixels.");
      const align=this.textAlign==="center"?1:["right","end"].includes(this.textAlign)?2:0;
      mark(5,x,y,+size[1],align,color.rgb,String(text).slice(0,40).toUpperCase());
    }
  });
  return function(time,dt,x,y,pressed,tap,tiltX,tiltY) {
    marks=0;ctx.beginPath();
    color=ink={name:"#000",rgb:0};
    ctx.globalAlpha=ctx.lineWidth=1;
    ctx.globalCompositeOperation="source-over";
    ctx.textAlign="start";ctx.font="10px sans-serif";
    const input={time,dt,x,y,pressed,tap,tiltX,tiltY};
    Object.defineProperty(input,"data",{get(){throw Error("Local data needs the computer. Use Stream sketch.");}});
    draw(ctx,input,state);
    if(!marks) throw Error("Draw at least one shape per frame.");
    if(!["lighter","source-over"].includes(ctx.globalCompositeOperation)) throw Error("Unsupported blend mode.");
  };
}
