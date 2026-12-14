using System;
using System.Drawing;
using System.IO;

internal static class WindowLayout {
    // Work in Windows screen pixels for positioning and save the size in 96-DPI units.
    public static Size Minimum(Rectangle area, double dpiScale) {
        return new Size(Math.Min(area.Width, (int)(720 * dpiScale)),
                        Math.Min(area.Height, (int)(520 * dpiScale)));
    }

    public static Rectangle Restore(Rectangle area, double dpiScale, string settings, out bool maximized) {
        var min = Minimum(area, dpiScale);
        int height = (int)Math.Round(Math.Max(830 * dpiScale, area.Height * 0.90));
        height = Math.Min(height, area.Height - 32);
        int width = (int)Math.Round(Math.Max(1180 * dpiScale, Math.Min(area.Width * 0.84, height * 1.85)));
        width = Math.Min(width, area.Width - 32);
        maximized = false;
        try {
            var values = File.ReadAllLines(settings);
            int w, h;
            if (values.Length == 3 && Int32.TryParse(values[0], out w) && Int32.TryParse(values[1], out h)
                && w >= 320 && w <= 32768 && h >= 240 && h <= 32768) {
                width = (int)Math.Round(w * dpiScale);
                height = (int)Math.Round(h * dpiScale);
                maximized = values[2] == "maximized";
            }
        } catch (IOException) {
            // First launch or unavailable settings.
        } catch (UnauthorizedAccessException) {}
        width = Math.Max(min.Width, Math.Min(width, area.Width));
        height = Math.Max(min.Height, Math.Min(height, area.Height));
        return new Rectangle(area.Left + (area.Width - width) / 2,
                             area.Top + (area.Height - height) / 2, width, height);
    }

    public static void Save(Size size, bool maximized, double dpiScale, string settings) {
        if (size.Width <= 0 || size.Height <= 0) return;
        try {
            File.WriteAllLines(settings, new[] {
                ((int)Math.Round(size.Width / dpiScale)).ToString(),
                ((int)Math.Round(size.Height / dpiScale)).ToString(),
                maximized ? "maximized" : "normal"
            });
        } catch (IOException) {
            // An unavailable preferences file must never prevent quitting.
        } catch (UnauthorizedAccessException) {}
    }

    public static double Zoom(Size client, double dpiScale) {
        // Scale the editor along with large windows, without doubling Windows display scaling.
        double fit = Math.Min(client.Width / 1340.0, client.Height / 810.0) / dpiScale;
        return Math.Max(1.0, Math.Min(2.0, Math.Floor(fit * 20) / 20));
    }
}
