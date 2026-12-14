// Tilt to bend the threads. Tap to change the dye.
if (input.tap) state.hue = ((state.hue ?? 316) + 82) % 360;
const t = input.time * .62;
const twist = input.pressed ? input.x/96 - 1 : input.tiltX;
ctx.globalCompositeOperation = "lighter";
ctx.lineWidth = 1;
for (let i = 0; i < 64; i++) {
  const a = Math.PI * 2 * i / 64;
  const b = 3*a + t + twist * 1.7 + .55 * Math.sin(t+a*2);
  ctx.strokeStyle = "hsl(" + ((state.hue ?? 316) + i*1.4) + ",95%,62%)";
  ctx.beginPath();
  ctx.moveTo(96 + 83 * Math.cos(a),96 + 83 * Math.sin(a));
  ctx.lineTo(96 + 53 * Math.cos(b),96 + 53 * Math.sin(b));
  ctx.stroke();
}
