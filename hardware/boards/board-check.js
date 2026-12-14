// Orbit board check. Touch each target, drag around the rim, then tilt.
// Red, green, blue bars should read left to right with TOP upright.
const colors = ["#ff2626","#18ed53","#2670ff"];
const points = [[96,96],[96,19],[173,96],[96,173],[19,96]];
state.hits ??= 0;
ctx.strokeStyle = "#879fc6";
ctx.lineWidth = 1;
ctx.beginPath();
ctx.arc(96,96,93,0,Math.PI*2);
ctx.stroke();
ctx.textAlign = "center";
ctx.font = "12px monospace";
ctx.fillStyle = "white";
ctx.fillText("TOP",96,41);
for (let i=0;i<3;i++) {
  ctx.fillStyle = colors[i];
  ctx.fillRect(56+27*i,48,25,12);
}
for (let i=0;i<points.length;i++) {
  const [x,y] = points[i];
  if ((input.tap || input.pressed) && Math.hypot(input.x-x,input.y-y)<15) state.hits |= 1<<i;
  ctx.fillStyle = state.hits & (1<<i) ? "#51ffd0" : "#5c7494";
  ctx.beginPath();
  ctx.arc(x,y,9,0,Math.PI*2);
  ctx.fill();
}
ctx.fillStyle = "white";
ctx.fillText(state.hits===31 ? "TOUCH OK" : "TAP 5 DOTS",96,129);
ctx.fillStyle = "#ffbc42";
ctx.fillRect(94+input.tiltX*35,94+input.tiltY*35,5,5);
if (input.pressed) {
  ctx.fillStyle = "white";
  ctx.fillRect(input.x-2,input.y-2,5,5);
}
