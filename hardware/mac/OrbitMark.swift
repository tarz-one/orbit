import SwiftUI

struct OrbitMark: View {
    var glow = true
    var body: some View {
        ZStack {
            Ellipse().stroke(Color(red: 0.30, green: 0.57, blue: 1).opacity(0.5), lineWidth: 2).frame(width: 49, height: 18).rotationEffect(.degrees(-25))
            Circle().fill(LinearGradient(colors: [Color(red: 0.70, green: 0.91, blue: 1), Color(red: 0.15, green: 0.39, blue: 0.96), Color(red: 0.025, green: 0.055, blue: 0.20)], startPoint: .topLeading, endPoint: .bottomTrailing)).frame(width: 30, height: 30).shadow(color: .blue.opacity(glow ? 0.5 : 0), radius: 9)
            Ellipse().trim(from: 0, to: 0.5).stroke(Color(red: 0.77, green: 0.94, blue: 1), style: StrokeStyle(lineWidth: 2.4, lineCap: .round)).frame(width: 49, height: 18).rotationEffect(.degrees(-25)).shadow(color: .blue.opacity(glow ? 0.8 : 0), radius: 4)
        }.frame(width: 50, height: 42)
    }
}
