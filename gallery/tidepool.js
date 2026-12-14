// Tap to reverse the current. Drag to move its center.
if (input.tap) state.spin = -(state.spin ?? 1);
state.angle = (state.angle ?? 0) + input.dt * (state.spin ?? 1);
const x = input.pressed ? input.x : 96 + 42 * input.tiltX;
const y = input.pressed ? input.y : 96 + 42 * input.tiltY;
ctx.globalCompositeOperation = "lighter";
for (let i = 0; i < 14; i++) {
  const t = state.angle * 1.3 + i * .29;
  const r = 15 + i * 4.6;
  const u = x + Math.cos(t) * 14;
  const v = y + Math.sin(t) * 14;
  ctx.beginPath();
  ctx.arc(u, v, r, 0, 2 * Math.PI);
  ctx.strokeStyle = "hsl(" + (168 + i * 5) + ",84%,56%)";
  ctx.lineWidth = 2;
  ctx.stroke();
  ctx.beginPath();
  ctx.arc(u + r * Math.cos(t), v + r * Math.sin(t), 3, 0, Math.PI * 2);
  ctx.fillStyle = "#f6edbe";
  ctx.fill();
}
