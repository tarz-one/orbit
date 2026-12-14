import AppKit

// Finder positions the real bundle and Applications link on either side of the arrow.
let canvas = NSRect(x: 0, y: 0, width: 640, height: 360)
func color(_ value: Int, alpha: CGFloat = 1) -> NSColor {
    NSColor(srgbRed: CGFloat((value >> 16) & 255) / 255,
            green: CGFloat((value >> 8) & 255) / 255, blue: CGFloat(value & 255) / 255, alpha: alpha)
}
func caption(_ text: String, _ centerY: CGFloat, _ size: CGFloat, _ weight: NSFont.Weight, _ ink: Int) {
    let style: [NSAttributedString.Key: Any] = [
        .font: NSFont.systemFont(ofSize: size, weight: weight), .foregroundColor: color(ink)
    ]
    let bounds = (text as NSString).size(withAttributes: style)
    (text as NSString).draw(at: NSPoint(x: (canvas.width - bounds.width) / 2,
                                      y: centerY - bounds.height / 2), withAttributes: style)
}

for scale in [1, 2] {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 640 * scale, pixelsHigh: 360 * scale,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB,
        bytesPerRow: 0, bitsPerPixel: 0)!
    rep.size = canvas.size
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
    NSGradient(colors: [color(0xffffff), color(0xeef2fc), color(0xd6dff5)])!
        .draw(in: canvas, relativeCenterPosition: NSPoint(x: -0.1, y: 0.42))
    NSGraphicsContext.saveGraphicsState()
    let shift = NSAffineTransform()
    shift.translateX(by: 320, yBy: 180)
    shift.rotate(byDegrees: 17)
    shift.concat()
    for offset in [CGFloat(0), 15, 42] {
        let curve = NSBezierPath(ovalIn: NSRect(x: -390 - offset, y: -167 - offset,
                                                  width: 780 + 2 * offset, height: 334 + 2 * offset))
        color(0x4551c1, alpha: 0.12).setStroke()
        curve.lineWidth = 1
        curve.stroke()
    }
    NSGraphicsContext.restoreGraphicsState()
    caption("Orbit Studio", 305, 31, .bold, 0x152036)
    caption("Drag Orbit Studio to Applications.", 268, 16, .medium, 0x43536e)
    color(0x414bca).setStroke()
    let arrow = NSBezierPath()
    arrow.move(to: NSPoint(x: 289, y: 172))
    arrow.line(to: NSPoint(x: 351, y: 172))
    arrow.move(to: NSPoint(x: 337, y: 186))
    arrow.line(to: NSPoint(x: 351, y: 172))
    arrow.line(to: NSPoint(x: 337, y: 158))
    arrow.lineWidth = 4
    arrow.lineCapStyle = .round
    arrow.lineJoinStyle = .round
    arrow.stroke()
    caption("Once copied, eject this disk and open Orbit Studio from Applications.", 35, 13, .medium, 0x425374)
    NSGraphicsContext.restoreGraphicsState()
    let file = scale == 1 ? "Install.png" : "Install@2x.png"
    try rep.representation(using: .png, properties: [:])!
        .write(to: URL(fileURLWithPath: CommandLine.arguments[1]).appendingPathComponent(file))
}
