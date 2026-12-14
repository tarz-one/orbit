// Connect your own tracker with Local data.
// Post {data: {value: 72, label: "REMAINING"}} from a script.
const {tap, data, time} = input;
if (tap) state.demo = ((state.demo ?? 62) + 10) % 101;
const value = Math.max(0, Math.min(100,
  Number(data.value ?? state.demo ?? 62)));
for (let i = 0; i < 100; i++) {
  const a = i * .062832 - Math.PI / 2;
  ctx.strokeStyle = i < value
    ? "hsl(" + (169 + i) + ",90%,68%)" : "#202738";
  ctx.lineWidth = 3;
  ctx.beginPath();
  for (const r of [69, i % 10 ? 78 : 84])
    ctx.lineTo(96 + r * Math.cos(a), 96 + r * Math.sin(a));
  ctx.stroke();
}
ctx.fillStyle = "white";
ctx.textAlign = "center";
ctx.font = "bold 35px sans-serif";
ctx.fillText(Math.round(value) + "%", 96, 100);
ctx.font = "10px monospace";
ctx.fillStyle = "#9eb2db";
ctx.fillText(String(data.label ?? "DEMO").slice(0, 16), 96, 122);
