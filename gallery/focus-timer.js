// Orbit Sketch · set a duration below. Tap to start, pause or restart when finished.
const minutes = 25;
const duration = minutes * 60;
state.left ??= duration;
if (input.tap) {
  if (state.left <= 0) state.left = duration;
  state.running = !state.running;
  if (state.running) state.end = input.time + state.left;
}
if (state.running) {
  state.left = Math.max(0, state.end - input.time);
  if (state.left === 0) state.running = false;
}
const active = state.left > 0;
const progress = state.left / duration;
const color = active ? "#77eecc" : "#ffb87c";
for (let i = 0; i < 120; i++) {
  const a = i * Math.PI / 60 - Math.PI / 2;
  const r = 83 + (i % 10 === 0 ? 4 : 0);
  ctx.strokeStyle = i < progress * 120 || !active ? color : "#202d43";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(96 + 75 * Math.cos(a), 96 + 75 * Math.sin(a));
  ctx.lineTo(96 + r * Math.cos(a), 96 + r * Math.sin(a));
  ctx.stroke();
}
const seconds = Math.ceil(state.left);
ctx.textAlign = "center";
ctx.fillStyle = "white";
ctx.font = "bold 36px monospace";
ctx.fillText(Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0"), 96, 100);
ctx.fillStyle = color;
ctx.font = "10px sans-serif";
ctx.fillText(state.running ? "TAP TO PAUSE" : active ? "TAP TO FOCUS" : "TIME FOR A BREAK", 96, 122);
