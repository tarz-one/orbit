// Decode only local GIF and QuickTime-family files. Orbit uses silent RGB565 frames.
import Foundation
import ImageIO
import AVFoundation
import CoreGraphics

enum MediaError: Error { case invalid, unreadable, render }
struct Clip {
    let duration: Double
    let width: Int
    let height: Int
    let codec: String
    let frame: (Double) throws -> CGImage

    static func read(_ url: URL) async throws -> Clip {
        let file = try FileHandle(forReadingFrom: url)
        let header = try file.read(upToCount: 12) ?? Data()
        try file.close()
        if header.starts(with: Data("GIF8".utf8)) {
            guard let src = CGImageSourceCreateWithURL(url as CFURL, nil),
                  let first = CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString:Any],
                  let w = first[kCGImagePropertyPixelWidth] as? Int,
                  let h = first[kCGImagePropertyPixelHeight] as? Int else { throw MediaError.invalid }
            var ends = [Double](), elapsed = 0.0
            let count = CGImageSourceGetCount(src)
            guard (1...12000).contains(count) else { throw MediaError.invalid }
            for index in 0..<count {
                let properties = CGImageSourceCopyPropertiesAtIndex(src, index, nil) as? [CFString:Any]
                let gif = properties?[kCGImagePropertyGIFDictionary] as? [CFString:Any]
                let delay = (gif?[kCGImagePropertyGIFUnclampedDelayTime] ?? gif?[kCGImagePropertyGIFDelayTime]) as? Double ?? 0.1
                elapsed += count == 1 ? 1 : (delay < 0.011 ? 0.1 : delay)
                ends.append(elapsed)
                if elapsed > 120.001 { break }
            }
            return Clip(duration: elapsed, width: w, height: h, codec: "gif") { t in
                let index = ends.firstIndex { $0 > t } ?? (ends.count - 1)
                guard let image = CGImageSourceCreateImageAtIndex(src, index, nil) else { throw MediaError.unreadable }
                return image
            }
        }
        guard header.count == 12, ["ftyp","moov","wide","mdat"].contains(String(decoding: header[4..<8], as: UTF8.self)) else { throw MediaError.invalid }
        let asset = AVURLAsset(url: url, options: [
            AVURLAssetOverrideMIMETypeKey: header.suffix(4) == Data("qt  ".utf8) ? "video/quicktime" : "video/mp4",
            AVURLAssetReferenceRestrictionsKey: AVAssetReferenceRestrictions.forbidAll.rawValue,
            AVURLAssetPreferPreciseDurationAndTimingKey: true
        ])
        guard let track = try await asset.loadTracks(withMediaType: .video).first else { throw MediaError.invalid }
        let size = try await track.load(.naturalSize)
        let duration = try await asset.load(.duration).seconds
        let generator = AVAssetImageGenerator(asset: asset)
        generator.appliesPreferredTrackTransform = true
        generator.requestedTimeToleranceAfter = .zero
        generator.requestedTimeToleranceBefore = .zero
        generator.maximumSize = CGSize(width: 768, height: 768)
        return Clip(duration: duration, width: Int(size.width), height: Int(size.height), codec: "video") { t in
            try generator.copyCGImage(at: CMTime(seconds: t, preferredTimescale: 60000), actualTime: nil)
        }
    }
}

func render(_ image: CGImage, contain: Bool) throws -> Data {
    let side = 192
    guard let context = CGContext(data: nil, width: side, height: side, bitsPerComponent: 8,
        bytesPerRow: side*4, space: CGColorSpaceCreateDeviceRGB(),
        bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue),
        let pixels = context.data?.assumingMemoryBound(to: UInt8.self) else { throw MediaError.render }
    context.setFillColor(gray: 0, alpha: 1)
    context.fill(CGRect(x: 0, y: 0, width: side, height: side))
    let scale = 192 / CGFloat(contain ? max(image.width, image.height) : min(image.width, image.height))
    let w = CGFloat(image.width)*scale, h = CGFloat(image.height)*scale
    context.interpolationQuality = .high
    context.draw(image, in: CGRect(x: (192-w)/2, y: (192-h)/2, width: w, height: h))
    var bytes = Data(capacity: side*side*2)
    for i in stride(from: 0, to: side*side*4, by: 4) {
        bytes.append((pixels[i+1] << 3 & 0xe0) | (pixels[i+2] >> 3))
        bytes.append((pixels[i] & 0xf8) | (pixels[i+1] >> 5))
    }
    return bytes
}

@main struct OrbitMedia {
    static func main() async {
        do {
            let args = CommandLine.arguments
            guard args.count >= 3 else { throw MediaError.invalid }
            let clip = try await Clip.read(URL(fileURLWithPath: args[2]))
            if args[1] == "probe" {
                let stream: [String:Any] = ["duration": clip.duration, "width": clip.width,
                                           "height": clip.height, "codec_name": clip.codec]
                try FileHandle.standardOutput.write(contentsOf: JSONSerialization.data(withJSONObject: ["streams":[stream]]))
                return
            }
            guard args.count == 8, args[1] == "decode", let start = Double(args[3]),
                  let duration = Double(args[4]), let fps = Int(args[6]), [10,12].contains(fps),
                  start >= 0, start < clip.duration, duration > 0, duration <= 120,
                  clip.duration <= 120, max(clip.width, clip.height) <= 4096 else { throw MediaError.invalid }
            let output: FileHandle
            if args[7] == "pipe:1" {
                output = .standardOutput
            } else {
                guard FileManager.default.createFile(atPath: args[7], contents: nil, attributes: [.posixPermissions: 0o600]),
                      let handle = FileHandle(forWritingAtPath: args[7]) else { throw MediaError.invalid }
                output = handle
            }
            let count = min(fps == 10 ? 1200 : 72, max(1, Int((duration * Double(fps)).rounded())))
            for index in 0..<count {
                try autoreleasepool {
                    let frame = try clip.frame(start + Double(index)/Double(fps))
                    try output.write(contentsOf: render(frame, contain: args[5] == "contain"))
                }
            }
            try output.close()
        } catch {
            FileHandle.standardError.write(Data("Could not decode local media.\n".utf8))
            exit(1)
        }
    }
}
