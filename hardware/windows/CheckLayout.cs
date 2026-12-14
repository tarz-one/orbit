using System;
using System.Drawing;
using System.IO;

static class CheckLayout {
    static void Check(bool ok, string name) {
        if (!ok) throw new Exception("Failed window check: " + name);
    }

    static void Main() {
        var path = Path.GetTempFileName();
        try {
            bool max;
            var laptop = new Rectangle(0, 0, 1366, 728);
            var desktop = new Rectangle(0, 0, 1920, 1040);
            var uhd = new Rectangle(-3840, 80, 3840, 2080);
            var small = WindowLayout.Restore(laptop, 1, path, out max);
            Check(laptop.Contains(small) && small.Height > 650 && !max, "laptop taskbar");
            var first = WindowLayout.Restore(desktop, 1, path, out max);
            Check(first.Width >= 1600 && first.Height >= 920 && desktop.Contains(first), "1080p");
            var large = WindowLayout.Restore(uhd, 2, path, out max);
            Check(uhd.Contains(large) && Math.Abs(large.Width - first.Width * 2) <= 1, "4K and negative origin");
            Check(WindowLayout.Zoom(new Size(1600, 910), 1) > 1, "content grows");
            Check(WindowLayout.Zoom(new Size(3200, 1820), 2) ==
                  WindowLayout.Zoom(new Size(1600, 910), 1), "avoid double scaling");
            WindowLayout.Save(new Size(1800, 1200), true, 1.5, path);
            var restored = WindowLayout.Restore(desktop, 1, path, out max);
            Check(restored.Size == new Size(1200, 800) && max, "resize and maximize");
            Check(laptop.Contains(WindowLayout.Restore(laptop, 1, path, out max)), "smaller display");
            File.WriteAllText(path, "broken");
            Check(WindowLayout.Restore(desktop, 1, path, out max) == first && !max, "invalid settings");
            Console.WriteLine("Window sizing, DPI, zoom, and restore checks passed.");
        } finally { File.Delete(path); }
    }
}
