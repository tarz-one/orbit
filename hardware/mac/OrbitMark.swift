import SwiftUI

struct OrbitMark: View {
    var glow = true
    var body: some View {
        Image(nsImage: NSWorkspace.shared.icon(forFile: Bundle.main.bundlePath))
            .resizable().scaledToFit().frame(width: 58, height: 58)
            .shadow(color: .blue.opacity(glow ? 0.32 : 0), radius: 9)
    }
}
