// Drag the light. Tap to release a wave.
const {time, x, y, pressed, tap, tiltX, tiltY} = input;
if (tap) state.start = time;
const wave = Math.exp(-3 * (time - (state.start ?? -10)));
ctx.globalCompositeOperation = "lighter";
for (let i = 0; i < 138; i++) {
  const a = i * 2.4 + time * .46;
  const r = Math.sqrt(i / 138) * (pressed ? 48 : 79)
    + wave * 60 + 9 * Math.sin(4 * a - time * 3);
  const u = (pressed ? x : 96 + tiltX * 42) + r * Math.cos(a);
  const v = (pressed ? y : 96 + tiltY * 42) + r * Math.sin(a);
  ctx.fillStyle = "hsl(" + (190 + i * .74) + ",95%,65%)";
  for (const size of [5, 1.6]) {
    ctx.globalAlpha = size > 2 ? .09 : .96;
    ctx.beginPath();
    ctx.arc(u, v, size, 0, 2 * Math.PI);
    ctx.fill();
  }
}
