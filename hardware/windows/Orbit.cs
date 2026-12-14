using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

[assembly: System.Reflection.AssemblyTitle("Orbit Studio")]
[assembly: System.Reflection.AssemblyVersion("0.13.1.0")]

sealed class Orbit : Form {
    readonly WebView2 browser = new WebView2 { Dock = DockStyle.Fill };
    readonly string root = AppDomain.CurrentDomain.BaseDirectory;
    readonly bool smoke;
    readonly string home;
    readonly int port;
    double dpiScale;
    bool lastMaximized;
    string WindowSettings { get { return Path.Combine(home, "window.txt"); } }
    Process bridge;
    bool closing;
    int result = 1;

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern bool SetProcessDPIAware();

    [STAThread]
    static int Main(string[] args) {
        SetProcessDPIAware();
        Application.EnableVisualStyles();
        bool smoke = args.Length == 1 && args[0] == "--smoke";
        bool first;
        using (var mutex = new Mutex(true, smoke ? "Local\\OrbitStudioTest" : "Local\\OrbitStudio", out first)) {
            if (!first) {
                if (!smoke) MessageBox.Show("Orbit Studio is already running.", "Orbit Studio");
                return 1;
            }
            using (var form = new Orbit(smoke)) {
                Application.Run(form);
                return form.result;
            }
        }
    }

    Orbit(bool test) {
        smoke = test;
        port = smoke ? 18769 : 18766;
        home = smoke ? Path.Combine(Path.GetTempPath(), "Orbit Test " + Guid.NewGuid()) :
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Orbit Studio");
        Text = "Orbit Studio";
        Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        StartPosition = FormStartPosition.Manual;
        AutoScaleMode = AutoScaleMode.None;
        var area = Screen.FromPoint(Cursor.Position).WorkingArea;
        using (var graphics = CreateGraphics()) dpiScale = graphics.DpiX / 96.0;
        MinimumSize = WindowLayout.Minimum(area, dpiScale);
        Bounds = WindowLayout.Restore(area, dpiScale, WindowSettings, out lastMaximized);
        if (lastMaximized) WindowState = FormWindowState.Maximized;
        Resize += delegate {
            if (WindowState == FormWindowState.Minimized) return;
            lastMaximized = WindowState == FormWindowState.Maximized;
            UpdateZoom();
        };
        FormClosing += delegate {
            if (!smoke && result == 0) {
                var size = WindowState == FormWindowState.Normal ? Size : RestoreBounds.Size;
                WindowLayout.Save(size, lastMaximized, dpiScale, WindowSettings);
            }
        };
        Controls.Add(browser);
        Shown += Start;
        FormClosed += delegate {
            closing = true;
            if (bridge != null) {
                if (!bridge.HasExited) {
                    bridge.StandardInput.Close();
                    if (!bridge.WaitForExit(2000)) bridge.Kill();
                }
                bridge.Dispose();
            }
        };
    }

    void UpdateZoom() {
        if (closing || browser.CoreWebView2 == null) return;
        double zoom = WindowLayout.Zoom(ClientSize, dpiScale);
        if (Math.Abs(browser.ZoomFactor - zoom) > 0.001) browser.ZoomFactor = zoom;
    }

    static string LanAddress() {
        foreach (var adapter in NetworkInterface.GetAllNetworkInterfaces()
            .Where(i => i.OperationalStatus == OperationalStatus.Up &&
                (i.NetworkInterfaceType == NetworkInterfaceType.Wireless80211 ||
                 i.NetworkInterfaceType == NetworkInterfaceType.Ethernet))
            .OrderBy(i => i.NetworkInterfaceType == NetworkInterfaceType.Wireless80211 ? 0 : 1)) {
            var props = adapter.GetIPProperties();
            if (!props.GatewayAddresses.Any(g => g.Address.AddressFamily == AddressFamily.InterNetwork)) continue;
            foreach (var addr in props.UnicastAddresses.Select(a => a.Address)) {
                if (addr.AddressFamily != AddressFamily.InterNetwork) continue;
                var b = addr.GetAddressBytes();
                if (b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] < 32) ||
                    (b[0] == 192 && b[1] == 168)) return addr.ToString();
            }
        }
        return null;
    }

    async void Start(object sender, EventArgs args) {
        try {
            Directory.CreateDirectory(home);
            string address = "http://127.0.0.1:" + port;
            string lan = smoke ? null : LanAddress();
            var info = new ProcessStartInfo(Path.Combine(root, @"runtime\python.exe"),
                "-X utf8 -B \"" + Path.Combine(root, @"bridge\server.py") +
                "\" --port " + port + " --support \"" + home + "\" --follow-parent" +
                (lan == null ? "" : " --lan-ip " + lan)) {
                WorkingDirectory = home, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true
            };
            // Only open the editor after this process has successfully bound its own socket.
            var ready = new TaskCompletionSource<bool>();
            bridge = Process.Start(info);
            bridge.OutputDataReceived += (s, e) => {
                if (e.Data == "Orbit Studio: " + address) ready.TrySetResult(true);
                if (e.Data == null) ready.TrySetResult(false);
            };
            bridge.ErrorDataReceived += (s, e) => {
                if (smoke && e.Data != null) Console.Error.WriteLine(e.Data);
            };
            bridge.BeginOutputReadLine();
            bridge.BeginErrorReadLine();
            if (await Task.WhenAny(ready.Task, Task.Delay(15000)) != ready.Task || !ready.Task.Result)
                throw new Exception("Could not start the local display service. Close any other copy of Orbit and try again.");
            if (closing) return;
            var env = await CoreWebView2Environment.CreateAsync(null, Path.Combine(home, "WebView"));
            if (closing) return;
            await browser.EnsureCoreWebView2Async(env);
            browser.CoreWebView2.NavigationStarting += (s, e) => {
                Uri uri;
                e.Cancel = !Uri.TryCreate(e.Uri, UriKind.Absolute, out uri) ||
                    uri.GetLeftPart(UriPartial.Authority) != address;
            };
            browser.CoreWebView2.NewWindowRequested += (s, e) => { e.Handled = true; };
            browser.CoreWebView2.Settings.AreDevToolsEnabled = false;
            browser.CoreWebView2.Settings.AreDefaultContextMenusEnabled = false;
            browser.CoreWebView2.Settings.IsStatusBarEnabled = false;
            UpdateZoom();
            browser.CoreWebView2.Navigate(address + "/modes");
            if (smoke) {
                for (int i = 0; i < 80; ++i) {
                    await Task.Delay(250);
                    if (await browser.ExecuteScriptAsync("document.querySelectorAll('#mode-list button').length === 6" +
                        " && document.querySelectorAll('nav a').length === 5") == "true") {
                        browser.CoreWebView2.Navigate(address + "/sketches");
                        for (int j = 0; j < 40; ++j) {
                            await Task.Delay(250);
                            if (await browser.ExecuteScriptAsync("document.getElementById('hint')?.textContent.startsWith('Running locally')" +
                                " && document.querySelectorAll('#shelf button').length >= 6 && document.getElementById('capability').textContent.includes('Offline')" +
                                " && document.getElementById('install').disabled && !document.getElementById('usb').disabled") == "true") {
                                result = 0;
                                break;
                            }
                        }
                        break;
                    }
                }
                Close();
            } else result = 0;
        } catch (Exception error) {
            if (closing) return;
            if (smoke) Console.Error.WriteLine(error);
            else MessageBox.Show(this, error is WebView2RuntimeNotFoundException ?
                "Install the Microsoft Edge WebView2 Runtime, then reopen Orbit." : error.Message,
                "Orbit Studio", MessageBoxButtons.OK, MessageBoxIcon.Error);
            Close();
        }
    }
}
