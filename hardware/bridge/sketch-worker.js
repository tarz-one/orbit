// This worker is served with a separate no-network content security policy.
// The editor only accepts fixed-size RGBA pixel buffers and plain error text.
"use strict";
const surface = new OffscreenCanvas(384, 384);
const ctx = surface.getContext("2d", { alpha: false, willReadFrequently: true });
const state = {};
let draw;
self.onmessage = ({data}) => {
  try {
    if (typeof data.source === "string") {
      draw = new Function("ctx", "input", "state", '"use strict";\n' + data.source);
      if(data.check) {
        const simulate=orbitDevice(()=>{},draw);
        simulate(0,0,96,96,false,false,0,0);
        simulate(1/20,1/20,42,100,true,true,.6,-.25);
        simulate(2/20,1/20,72,118,false,false,-.6,.25);
        self.postMessage({ok:true});
      }
      return;
    }
    ctx.save();
    ctx.setTransform(2, 0, 0, 2, 0, 0);
    ctx.fillStyle = "#000";
    ctx.fillRect(0, 0, 192, 192);
    draw(ctx, data.input, state);
    ctx.restore();
    const pixels = ctx.getImageData(0, 0, 384, 384).data.buffer;
    self.postMessage(pixels, [pixels]);
  } catch (error) {
    self.postMessage({error: String(error).slice(0, 260)});
  }
};
