// Steer through a star field. Tap to jump to light speed.
if (input.tap) state.jump = input.time;
const cx = input.pressed ? input.x : 96 + input.tiltX * 60;
const cy = input.pressed ? input.y : 96 + input.tiltY * 60;
const boost = Math.exp(-2 * (input.time - (state.jump ?? -10)));
state.t = (state.t ?? 0) + input.dt * (.19 + boost);
ctx.globalCompositeOperation = "lighter";
for (let i=0; i<106; i++) {
  const a = 2.39996 * i + input.time * .055;
  const z = (state.t + i * .7361) % 1;
  const r = z * z * 103 + 4;
  const length = r * (.12 + .46 * boost);
  ctx.lineWidth = 1 + z*z*2;
  ctx.strokeStyle = i%5 === 0 ? "#ff9c6b" : i%3 === 0 ? "#9363ff" : "#82e1ff";
  ctx.globalAlpha = .15 + z * .85;
  ctx.beginPath();
  ctx.moveTo(cx + (r-length)*Math.cos(a), cy + (r-length)*Math.sin(a));
  ctx.lineTo(cx + r*Math.cos(a), cy + r*Math.sin(a));
  ctx.stroke();
}
