import AppKit
import SwiftUI
@preconcurrency import WebKit
import UniformTypeIdentifiers
import Darwin

@MainActor final class OrbitRuntime: ObservableObject {
    @Published var ready = false
    @Published var message = "Connecting your display workspace…"
    @Published var page = "Modes"
    @Published var reloadID = UUID()
    private var process: Process?
    private var timer: Timer?
    private var launching = false
    private var stopping = false
    private var failures = 0
    private var restartCount = 0
    let home = URL(string: "http://127.0.0.1:18766/")!
    let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!.appendingPathComponent("Orbit Studio", isDirectory: true)

    func start() {
        guard timer == nil else { return }
        Task { await check(startIfMissing: true) }
        timer = Timer.scheduledTimer(withTimeInterval: 10, repeats: true) { [weak self] _ in
            Task { @MainActor in await self?.check(startIfMissing: true) }
        }
    }
    private func alive() async -> Bool {
        var request = URLRequest(url: home.appendingPathComponent("health"))
        request.timeoutInterval = 3
        request.cachePolicy = .reloadIgnoringLocalCacheData
        do {
            let (data, response) = try await URLSession.shared.data(for: request)
            guard (response as? HTTPURLResponse)?.statusCode == 200,
                  let value = try JSONSerialization.jsonObject(with: data) as? [String: Any],
                  value["app"] as? String == "Orbit Studio", value["bridge"] as? String == "running" else { return false }
            return true
        } catch { return false }
    }
    private func check(startIfMissing: Bool) async {
        guard !stopping else { return }
        if await alive() {
            if !ready { reloadID = UUID() }
            ready = true; message = "Mac connected"; failures = 0
            return
        }
        ready = false; failures += 1
        if launching { message = "Starting Orbit…"; return }
        if let process, process.isRunning {
            message = "Reconnecting…"
            if failures >= 3 { process.terminate() }
        } else if startIfMissing && restartCount < 5 {
            launch()
        } else {
            message = "The connection needs a restart."
        }
    }
    func retry() {
        restartCount = 0; failures = 0
        if let process, process.isRunning { process.terminate() }
        else { Task { await check(startIfMissing: true) } }
    }
    func refresh() { reloadID = UUID(); Task { await check(startIfMissing: true) } }
    private func launch() {
        guard !launching && !stopping else { return }
        launching = true; restartCount += 1; message = "Starting Orbit…"
        do {
            try FileManager.default.createDirectory(at: support, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
            guard let resources = Bundle.main.resourceURL else { throw NSError(domain: "Orbit", code: 1) }
            let task = Process()
            task.executableURL = resources.appendingPathComponent("tools/OrbitBridge/OrbitBridge")
            task.arguments = ["--port", "18766", "--support", support.path]
            if let address = localAddress() { task.arguments! += ["--lan-ip", address] }
            task.environment = ["PATH": "/usr/bin:/bin", "HOME": NSHomeDirectory(),
                                "TMPDIR": NSTemporaryDirectory(), "LANG": "en_US.UTF-8"]
            task.currentDirectoryURL = support
            let log = support.appendingPathComponent("bridge.log")
            if let attributes = try? FileManager.default.attributesOfItem(atPath: log.path),
               let size = attributes[.size] as? NSNumber, size.intValue > 1_000_000 {
                try Data().write(to: log)
            }
            if !FileManager.default.fileExists(atPath: log.path) {
                FileManager.default.createFile(atPath: log.path, contents: nil, attributes: [.posixPermissions: 0o600])
            }
            let output = try FileHandle(forWritingTo: log)
            try output.seekToEnd()
            task.standardOutput = output; task.standardError = output
            task.terminationHandler = { [weak self] _ in
                try? output.close()
                Task { @MainActor in
                    guard let self else { return }
                    self.process = nil; self.launching = false; self.ready = false
                    if !self.stopping {
                        self.message = self.restartCount < 5 ? "Reconnecting…" : "The connection needs a restart."
                    }
                }
            }
            process = task
            try task.run()
            launching = false
            Task { try? await Task.sleep(nanoseconds: 1_000_000_000); await check(startIfMissing: false) }
        } catch {
            launching = false; process = nil; message = "Orbit couldn’t start its local connection."
        }
    }
    func stop() {
        stopping = true; timer?.invalidate(); timer = nil
        if let process, process.isRunning { process.terminate() }
    }
    private func localAddress() -> String? {
        var addresses: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&addresses) == 0 else { return nil }
        defer { freeifaddrs(addresses) }
        var candidates: [(String, String)] = []
        var item = addresses
        while let current = item {
            defer { item = current.pointee.ifa_next }
            guard let address = current.pointee.ifa_addr, address.pointee.sa_family == UInt8(AF_INET),
                  current.pointee.ifa_flags & UInt32(IFF_UP) != 0 else { continue }
            let name = String(cString: current.pointee.ifa_name)
            guard name.hasPrefix("en") else { continue }
            var host = [CChar](repeating: 0, count: Int(NI_MAXHOST))
            if getnameinfo(address, socklen_t(address.pointee.sa_len), &host, socklen_t(host.count), nil, 0, NI_NUMERICHOST) == 0 {
                let ip = String(cString: host), parts = ip.split(separator: ".").compactMap { Int($0) }
                if parts.count == 4 && (parts[0] == 10 || (parts[0] == 192 && parts[1] == 168) || (parts[0] == 172 && (16...31).contains(parts[1]))) {
                    candidates.append((name, ip))
                }
            }
        }
        return candidates.sorted { $0.0 < $1.0 }.first?.1
    }
}


struct OrbitWebView: NSViewRepresentable {
    let url: URL
    let reloadID: UUID
    var onNavigate: (String) -> Void
    func makeCoordinator() -> Coordinator { Coordinator(onNavigate: onNavigate) }
    func makeNSView(context: Context) -> WKWebView {
        let view = WKWebView(frame: .zero)
        view.configuration.userContentController.add(context.coordinator, name: "orbitAppearance")
        view.navigationDelegate = context.coordinator
        view.uiDelegate = context.coordinator
        view.setValue(false, forKey: "drawsBackground")
        view.allowsBackForwardNavigationGestures = true
        return view
    }
    func updateNSView(_ view: WKWebView, context: Context) {
        if context.coordinator.url != url || context.coordinator.reloadID != reloadID {
            context.coordinator.url = url; context.coordinator.reloadID = reloadID
            view.load(URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData))
        }
    }
    class Coordinator: NSObject, WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler {
        func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
            guard message.name == "orbitAppearance", message.frameInfo.isMainFrame,
                  message.frameInfo.securityOrigin.host == "127.0.0.1",
                  message.frameInfo.securityOrigin.port == 18766,
                  let mode = message.body as? String, ["dark", "light"].contains(mode) else { return }
            UserDefaults.standard.set(mode, forKey: "orbitAppearance")
            message.webView?.window?.appearance = NSAppearance(named: mode == "dark" ? .darkAqua : .aqua)
        }
        var url: URL?; var reloadID: UUID?
        let onNavigate: (String) -> Void
        init(onNavigate: @escaping (String) -> Void) { self.onNavigate = onNavigate }
        func webView(_ webView: WKWebView, runOpenPanelWith parameters: WKOpenPanelParameters, initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping ([URL]?) -> Void) {
            guard frame.request.url?.host == "127.0.0.1", frame.request.url?.port == 18766, let window = webView.window,
                  window.attachedSheet == nil else { completionHandler(nil); return }
            let panel = NSOpenPanel()
            let sketch = frame.request.url?.path == "/sketches"
            panel.allowedContentTypes = sketch ? [.javaScript, .plainText] : [.gif, .mpeg4Movie, .quickTimeMovie]
            panel.allowsMultipleSelection = parameters.allowsMultipleSelection
            panel.canChooseDirectories = false
            panel.prompt = "Import"
            panel.message = sketch ? "Choose a JavaScript sketch you trust." : "Choose GIF, MP4 or MOV files."
            if !NSApp.isActive { NSApp.activate() }
            window.makeKeyAndOrderFront(nil)
            panel.beginSheetModal(for: window) { result in
                completionHandler(result == .OK ? panel.urls : nil)
            }
        }
        func webView(_ webView: WKWebView, decidePolicyFor navigationAction: WKNavigationAction, decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
            guard let url = navigationAction.request.url else { decisionHandler(.cancel); return }
            if url.host == "127.0.0.1" && url.port == 18766 && url.scheme == "http" {
                self.url = url
                onNavigate(["/setup":"Display", "/modes":"Modes", "/gifs":"Media", "/canvas":"Canvas", "/sketches":"Sketches"][url.path] ?? "Display")
                decisionHandler(.allow)
            }
            else {
                decisionHandler(.cancel)
            }
        }
    }
}

struct OrbitView: View {
    @ObservedObject var runtime: OrbitRuntime
    var body: some View {
        ZStack {
            Color(nsColor: .windowBackgroundColor)
            if runtime.ready {
                OrbitWebView(url: runtime.home.appendingPathComponent(
                    ["Modes":"modes", "Media":"gifs", "Display":"setup", "Canvas":"canvas", "Sketches":"sketches"][runtime.page] ?? "modes"),
                    reloadID: runtime.reloadID, onNavigate: { runtime.page = $0 })
            } else {
                VStack(spacing: 19) {
                    OrbitMark().scaleEffect(1.5).padding(.bottom, 15)
                    Text(runtime.message).font(.system(size: 18, weight: .medium))
                    Button("Try again") { runtime.retry() }.buttonStyle(.bordered)
                }
            }
        }.ignoresSafeArea(.container, edges: .top)
        .onAppear { runtime.start() }
    }
}

@MainActor final class OrbitDelegate: NSObject, NSApplicationDelegate {
    let runtime = OrbitRuntime()
    var window: NSWindow!
    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.setActivationPolicy(.regular)
        let menu = NSMenu(), appItem = NSMenuItem(), appMenu = NSMenu()
        appMenu.addItem(withTitle: "About Orbit", action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)), keyEquivalent: "")
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Refresh connection", action: #selector(refresh), keyEquivalent: "r")
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Hide Orbit", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        appMenu.addItem(withTitle: "Quit Orbit", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        appItem.submenu = appMenu; menu.addItem(appItem)
        let editItem = NSMenuItem(), edit = NSMenu(title: "Edit")
        for (title, action, key) in [("Copy", "copy:", "c"), ("Paste", "paste:", "v"), ("Select All", "selectAll:", "a")] {
            edit.addItem(withTitle: title, action: Selector(action), keyEquivalent: key)
        }
        editItem.submenu = edit; menu.addItem(editItem); NSApp.mainMenu = menu
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1160, height: 790), styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView], backing: .buffered, defer: false)
        window.title = "Orbit Studio"
        window.titlebarAppearsTransparent = true
        window.titleVisibility = .hidden
        window.titlebarSeparatorStyle = .none
        let dark = UserDefaults.standard.string(forKey: "orbitAppearance") == "dark"
        window.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        window.backgroundColor = .windowBackgroundColor
        window.minSize = NSSize(width: 960, height: 650); window.isReleasedWhenClosed = false
        window.contentView = NSHostingView(rootView: OrbitView(runtime: runtime))
        if !window.setFrameUsingName("OrbitStudioWindow") { window.center() }
        window.setFrameAutosaveName("OrbitStudioWindow")
        window.makeKeyAndOrderFront(nil); NSApp.activate(ignoringOtherApps: true)
    }
    @objc func refresh() { runtime.refresh() }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        window.makeKeyAndOrderFront(nil)
        window.attachedSheet?.makeKeyAndOrderFront(nil)
        return true
    }
    func applicationWillTerminate(_ notification: Notification) { runtime.stop() }
}

@main struct OrbitMain {
    @MainActor static func main() {
        let app = NSApplication.shared
        let delegate = OrbitDelegate()
        app.delegate = delegate
        app.run()
        _ = delegate
    }
}
