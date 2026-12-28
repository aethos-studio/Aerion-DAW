# Makes the Aetheris Suite's emblem from the artwork: takes the runes off its
# bands, engraves Ogham in their place, and cuts the emblem out of its plate.
#   powershell -File Ogham.ps1 -Artwork artwork.png -Out emblem.png
# Resources/Suite/suite-emblem.png is the result at 448 x 448. The Ogham reads
# Aetheris, Aerion, Aethos and Suite on the bands, and the Irish words ceol
# (music), fuaim (sound), guth (voice) and dan (song, poem) in the middle.
param([string]$Artwork, [string]$Out, [string]$OnDark = "")
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing,System.Core -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Drawing2D; using System.Linq; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class Ogham
{
    const int N = 1680;   // four times the emblem in the artwork
    static byte[] Read (Bitmap b)          { var d = b.LockBits (new Rectangle (0, 0, N, N), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb); var a = new byte[N * N * 4]; Marshal.Copy (d.Scan0, a, 0, a.Length); b.UnlockBits (d); return a; }
    static void Write (Bitmap b, byte[] a) { var d = b.LockBits (new Rectangle (0, 0, N, N), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb); Marshal.Copy (a, 0, d.Scan0, a.Length); b.UnlockBits (d); }
    static double Lum (byte[] a, int k)    { return 0.11 * a[4 * k] + 0.59 * a[4 * k + 1] + 0.30 * a[4 * k + 2]; }

    // Points one pixel apart along a smooth line.
    static List<PointF> Walk (float[] p)
    {
        var path = new GraphicsPath(); var pts = new PointF[p.Length / 2]; for (int i = 0; i < pts.Length; ++i) pts[i] = new PointF (p[2 * i], p[2 * i + 1]);
        if (pts.Length == 2) path.AddLine (pts[0], pts[1]); else path.AddCurve (pts, 0.5f); path.Flatten (new Matrix(), 0.1f);
        var q = path.PathPoints; var r = new List<PointF>(); float left = 0;
        for (int i = 1; i < q.Length; ++i) { float dx = q[i].X - q[i - 1].X, dy = q[i].Y - q[i - 1].Y, len = (float) Math.Sqrt (dx * dx + dy * dy); for (; left < len; left += 1) r.Add (new PointF (q[i - 1].X + dx * left / len, q[i - 1].Y + dy * left / len)); left -= len; }
        return r;
    }

    // Fills what is darker than the metal round it from the metal round it.
    static void Clean (byte[] a, List<PointF> line, float half)
    {
        var inside = new bool[N * N];
        foreach (var p in line) for (int y = (int) (p.Y - half); y <= p.Y + half; ++y) for (int x = (int) (p.X - half); x <= p.X + half; ++x) if ((x - p.X) * (x - p.X) + (y - p.Y) * (y - p.Y) <= half * half) inside[y * N + x] = true;
        var ink = new bool[N * N];
        for (int y = 40; y < N - 40; ++y) for (int x = 40; x < N - 40; ++x)
        {
            int k = y * N + x; if (! inside[k]) continue;
            var near = new List<double>(); for (int v = -28; v <= 28; v += 7) for (int u = -28; u <= 28; u += 7) if (inside[k + v * N + u]) near.Add (Lum (a, k + v * N + u));
            near.Sort(); if (Lum (a, k) < near[(int) (near.Count * 0.72)] * 0.93) for (int v = -5; v <= 5; ++v) for (int u = -5; u <= 5; ++u) if (u * u + v * v <= 27) ink[k + v * N + u] = true;
        }
        var from = (byte[]) a.Clone(); var random = new Random (5);
        for (int y = 40; y < N - 40; ++y) for (int x = 40; x < N - 40; ++x)
        {
            int k = y * N + x; if (! inside[k] || ! ink[k]) continue;
            double b = 0, g = 0, r = 0, all = 0;
            for (int v = -36; v <= 36; v += 2) for (int u = -36; u <= 36; u += 2) { int m = k + v * N + u; if (! inside[m] || ink[m]) continue; double w = 1.0 / (6 + u * u + v * v); w *= w; b += w * from[4 * m]; g += w * from[4 * m + 1]; r += w * from[4 * m + 2]; all += w; }
            if (all <= 0) continue;
            double grain = 3.0 * (random.NextDouble() - 0.5);
            a[4 * k] = (byte) Math.Max (0, Math.Min (255, b / all + grain)); a[4 * k + 1] = (byte) Math.Max (0, Math.Min (255, g / all + grain)); a[4 * k + 2] = (byte) Math.Max (0, Math.Min (255, r / all + grain));
        }
    }

    // The letters: side (-1 left of the reading direction, 1 right, 0 across, 2 slanting across) and number of strokes.
    static readonly Dictionary<char, int[]> Letters = new Dictionary<char, int[]> {
        { 'B', new[] { 1, 1 } }, { 'L', new[] { 1, 2 } }, { 'F', new[] { 1, 3 } }, { 'S', new[] { 1, 4 } }, { 'N', new[] { 1, 5 } }, { 'H', new[] { -1, 1 } }, { 'D', new[] { -1, 2 } }, { 'T', new[] { -1, 3 } }, { 'C', new[] { -1, 4 } }, { 'Q', new[] { -1, 5 } },
        { 'M', new[] { 2, 1 } }, { 'G', new[] { 2, 2 } }, { 'R', new[] { 2, 5 } }, { 'A', new[] { 0, 1 } }, { 'O', new[] { 0, 2 } }, { 'U', new[] { 0, 3 } }, { 'E', new[] { 0, 4 } }, { 'I', new[] { 0, 5 } } };

    static void Engrave (Graphics g, List<PointF> line, string word, float step, float gap, float reach)
    {
        float total = -gap - step; foreach (char c in word) total += Letters[c][1] * step + gap;
        float at = (line.Count - total) / 2; var strokes = new List<PointF[]>();
        int first = (int) Math.Max (0, at - 16), last = (int) Math.Min (line.Count - 1, at + total + 16);
        foreach (char c in word)
        {
            var l = Letters[c];
            for (int i = 0; i < l[1]; ++i, at += step)
            {
                int k = Math.Max (3, Math.Min (line.Count - 4, (int) at)); float dx = line[k + 3].X - line[k - 3].X, dy = line[k + 3].Y - line[k - 3].Y, len = (float) Math.Sqrt (dx * dx + dy * dy); dx /= len; dy /= len;
                float rx = -dy, ry = dx;   // to the right of the reading direction
                float a = l[0] == 1 ? 0 : -reach, b = l[0] == -1 ? 0 : reach, lean = l[0] == 2 ? 0.45f : 0; if (l[0] == 0) { a *= 0.62f; b *= 0.62f; }
                strokes.Add (new[] { new PointF (line[k].X + rx * a - dx * a * lean, line[k].Y + ry * a - dy * a * lean), new PointF (line[k].X + rx * b - dx * b * lean, line[k].Y + ry * b - dy * b * lean) });
            }
            at += gap;
        }
        var stem = line.GetRange (first, last - first).ToArray();
        // A cut in metal: light on its lower right edge, dark inside.
        foreach (var pass in new[] { new { off = 2.2f, width = 6.0f, colour = Color.FromArgb (150, 255, 255, 255) }, new { off = 0f, width = 5.6f, colour = Color.FromArgb (235, 26, 32, 38) }, new { off = -0.7f, width = 2.4f, colour = Color.FromArgb (255, 8, 11, 14) } })
            using (var pen = new Pen (pass.colour, pass.width) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
            {
                var s = g.Save(); g.TranslateTransform (pass.off, pass.off);
                g.DrawLines (pen, stem); foreach (var t in strokes) g.DrawLine (pen, t[0], t[1]); g.Restore (s);
            }
    }

    public static void Make (string artwork, string file, string onDark)
    {
        var big = new Bitmap (N, N, PixelFormat.Format32bppArgb);
        using (var from = new Bitmap (artwork)) using (var g = Graphics.FromImage (big)) { g.InterpolationMode = InterpolationMode.HighQualityBicubic; g.PixelOffsetMode = PixelOffsetMode.HighQuality; g.DrawImage (from, new Rectangle (0, 0, N, N), new Rectangle (495, 102, 420, 420), GraphicsUnit.Pixel); }
        var words = new[] { "AETHERIS", "AERION", "AETHOS", "SUITE", "CEOL", "FUAIM", "GUTH", "DAN" };
        var lines = new[] {
            Walk (new float[] { 528, 752, 466, 662, 440, 572, 432, 480, 440, 400, 470, 318 }), Walk (new float[] { 906, 572, 980, 520, 1060, 487, 1150, 478, 1230, 490, 1312, 530 }),
            Walk (new float[] { 268, 1108, 340, 1172, 420, 1212, 510, 1228, 600, 1216, 690, 1176, 762, 1124 }), Walk (new float[] { 1122, 922, 1175, 1005, 1212, 1085, 1230, 1170, 1226, 1255, 1200, 1340, 1150, 1412 }),
            Walk (new float[] { 728, 530, 980, 782 }), Walk (new float[] { 526, 950, 776, 698 }), Walk (new float[] { 892, 990, 1140, 742 }), Walk (new float[] { 690, 908, 942, 1158 }) };
        var a = Read (big); for (int i = 0; i < lines.Length; ++i) { int skip = i == 2 ? 96 : 58; Clean (a, lines[i].GetRange (skip, lines[i].Count - 58 - skip), i == 2 ? 43 : 34); } Write (big, a);
        using (var g = Graphics.FromImage (big)) { g.SmoothingMode = SmoothingMode.HighQuality; for (int i = 0; i < words.Length; ++i) Engrave (g, lines[i], words[i], i < 4 ? 10.6f : 12.5f, i < 4 ? 14 : 18, i < 4 ? 29 : 27); }

        // Cut it out, along its dark outline.
        var edge = new GraphicsPath(); edge.AddClosedCurve (new[] { 690,38, 790,55, 850,68, 900,48, 990,35, 1090,50, 1170,90, 1232,150, 1258,142, 1300,178, 1335,155, 1372,195, 1415,268, 1462,302, 1502,370, 1560,450, 1588,512, 1572,560, 1605,610, 1628,700, 1622,800, 1614,870,
            1630,960, 1615,1080, 1560,1190, 1492,1272, 1455,1385, 1375,1450, 1265,1490, 1200,1560, 1080,1622, 960,1637, 850,1614, 790,1620, 680,1622, 560,1580, 450,1490, 360,1465, 250,1400, 180,1290, 152,1200, 80,1100, 45,980, 48,870, 58,838, 40,720, 60,600, 120,500, 163,440, 183,360, 250,260, 330,205, 415,183, 470,120, 560,65, 620,45 }
            .Select ((v, i) => new { v, i }).GroupBy (q => q.i / 2).Select (q => new PointF (q.First().v, q.Last().v)).ToArray(), 0.35f);
        a = Read (big); var mask = new Bitmap (N, N, PixelFormat.Format32bppArgb); using (var g = Graphics.FromImage (mask)) { g.Clear (Color.Black); g.FillPath (Brushes.White, edge); }
        var cut = Read (mask); var soft = new float[N * N]; for (int k = 0; k < N * N; ++k) soft[k] = cut[4 * k] / 255f;
        for (int pass = 0; pass < 2; ++pass) for (int dir = 0; dir < 2; ++dir) { var t = new float[N * N]; int s = dir == 0 ? 1 : N; for (int y = 6; y < N - 6; ++y) for (int x = 6; x < N - 6; ++x) { int k = y * N + x; float sum = 0; for (int i = -5; i <= 5; ++i) sum += soft[k + i * s]; t[k] = sum / 11; } soft = t; }
        for (int k = 0; k < N * N; ++k) a[4 * k + 3] = (byte) (255 * soft[k]);
        Write (big, a);
        using (var small = new Bitmap (1024, 1024, PixelFormat.Format32bppArgb)) { using (var g = Graphics.FromImage (small)) { g.InterpolationMode = InterpolationMode.HighQualityBicubic; g.PixelOffsetMode = PixelOffsetMode.HighQuality; g.DrawImage (big, new Rectangle (0, 0, 1024, 1024)); } small.Save (file, ImageFormat.Png); }
        if (onDark != "") using (var b = new Bitmap (N, N)) { using (var g = Graphics.FromImage (b)) { g.Clear (Color.FromArgb (150, 60, 60)); g.DrawImage (big, 0, 0); } b.Save (onDark, ImageFormat.Png); }
    }
}
'@
[Ogham]::Make($Artwork, $Out, $OnDark)
