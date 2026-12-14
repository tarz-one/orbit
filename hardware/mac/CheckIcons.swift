import AppKit

// Small representations can be entirely blank even when the large Dock icon looks fine.
let folder = URL(fileURLWithPath: CommandLine.arguments[1])
for points in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let suffix = scale == 1 ? "" : "@2x"
        let name = "icon_\(points)x\(points)\(suffix).png"
        let data = try Data(contentsOf: folder.appendingPathComponent(name))
        let side = points * scale
        guard let rep = NSBitmapImageRep(data: data),
              rep.pixelsWide == side, rep.pixelsHigh == side else { fatalError("Bad dimensions in \(name)") }
        let strideBy = max(1, side / 64)
        var visible = 0
        for x in stride(from: 0, to: side, by: strideBy) {
            for y in stride(from: 0, to: side, by: strideBy) {
                if (rep.colorAt(x: x, y: y)?.alphaComponent ?? 0) > 0.1 { visible += 1 }
            }
        }
        precondition(visible * 10 > (side / strideBy) * (side / strideBy), "Empty image in \(name)")
    }
}
print("All ten Finder representations contain artwork.")
