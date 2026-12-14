function drawOrbitFrame(ctx, buffer) {
  const view = new DataView(buffer);
  const count = view.getUint16(0, true);
  if (buffer.byteLength !== 2 + count * 16) return;
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, 466, 466);
  ctx.lineCap = "round";
  for (let i = 0; i < count; i++) {
    const o = 2 + i * 16,
      shape = view.getUint8(o);
    const x = view.getInt16(o + 2, true),
      y = view.getInt16(o + 4, true);
    const x2 = view.getInt16(o + 6, true),
      y2 = view.getInt16(o + 8, true);
    const width = view.getInt16(o + 10, true),
      color = view.getUint32(o + 12, true);
    ctx.globalAlpha = view.getUint8(o + 1) / 255;
    ctx.beginPath();
    if (shape === 2 && width > x2) {
      const gradient = ctx.createRadialGradient(x, y, x2, x, y, width);
      const span = width * width - x2 * x2;
      const rgb = [color >> 16, (color >> 8) & 255, color & 255].join(",");
      for (let stop = 0; stop <= 8; stop++) {
        const t = stop / 8,
          radius = x2 + (width - x2) * t;
        const weight = (width * width - radius * radius) / span;
        gradient.addColorStop(t, "rgba(" + rgb + "," + weight * weight + ")");
      }
      ctx.fillStyle = gradient;
      ctx.arc(x, y, width, 0, Math.PI * 2);
      ctx.moveTo(x + x2, y);
      ctx.arc(x, y, x2, 0, Math.PI * 2, true);
      ctx.fill("evenodd");
    } else if (shape === 1) {
      ctx.fillStyle = "#" + color.toString(16).padStart(6, "0");
      ctx.arc(x, y, width, 0, Math.PI * 2);
      ctx.fill();
    } else if (shape === 0) {
      ctx.strokeStyle = "#" + color.toString(16).padStart(6, "0");
      ctx.lineWidth = width;
      ctx.moveTo(x, y);
      ctx.lineTo(x2, y2);
      ctx.stroke();
    }
  }
  ctx.globalAlpha = 1;
}
