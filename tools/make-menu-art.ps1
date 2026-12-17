# Aset menu utama v0.2.0 dari dua gambar desain di root repo (tidak di-commit):
#   main-menu-v2.png  layar menu utama (1672x941, dengan tombol dan teks)
#   menu-popup.png    kartu popup "Pilih versi game" (492x257)
# Skrip ini menghapus tombol dan teks dari latar (ditambal tekstur kertas),
# memotong sapuan kuas merah dan gelap menjadi sprite tanpa teks, mengosongkan
# kartu popup, dan merender font tulisan tangan (Ink Free; Segoe Print untuk
# Kirilik, Yu Gothic UI untuk Jepang). Teks digambar game sesuai bahasa.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-menu-art.ps1 [-Preview DIR]
#
# Hasil: switch\basara2-nx\native\basara2_menu_art.bin, ditanam ke NRO oleh
# native/basara2_menuart.cpp. Dijalankan tools/build-basara.sh bila sumbernya
# lebih baru. Format: "B2A1", jumlah entri, lalu tiap entri nama[12], lebar,
# tinggi, offset, ukuran (u32 LE); gambar RGBA8 baris atas dulu; font: tabel
# glyph {u32 codepoint, u32 offset, u16 lebar, u16 advance} lalu alpha 8-bit
# (lebar kolom entri = tinggi sel, tinggi = jumlah glyph).
param(
    [string]$Menu = (Join-Path $PSScriptRoot '..\main-menu-v2.png'),
    [string]$Popup = (Join-Path $PSScriptRoot '..\menu-popup.png'),
    [string]$Text = (Join-Path $PSScriptRoot '..\switch\basara2-nx\native\basara2_menu_text.inc'),
    [string]$Out = (Join-Path $PSScriptRoot '..\switch\basara2-nx\native\basara2_menu_art.bin'),
    [string]$Preview = ''
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public class Img {
    public int W, H;
    public int[] P; // 0xAARRGGBB
    public Img(int w, int h) { W = w; H = h; P = new int[w * h]; }
    public static Img Load(string path) {
        using (var src = new Bitmap(path))
        using (var b = new Bitmap(src.Width, src.Height, PixelFormat.Format32bppArgb)) {
            using (var g = Graphics.FromImage(b)) { g.DrawImage(src, 0, 0, src.Width, src.Height); }
            return From(b);
        }
    }
    static Img From(Bitmap b) {
        var img = new Img(b.Width, b.Height);
        var d = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        Marshal.Copy(d.Scan0, img.P, 0, img.P.Length);
        b.UnlockBits(d);
        return img;
    }
    public Bitmap ToBitmap() {
        var b = new Bitmap(W, H, PixelFormat.Format32bppArgb);
        var d = b.LockBits(new Rectangle(0, 0, W, H), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        Marshal.Copy(P, 0, d.Scan0, P.Length);
        b.UnlockBits(d);
        return b;
    }
    public Img Scaled(int w, int h) {
        using (var src = ToBitmap())
        using (var b = new Bitmap(w, h, PixelFormat.Format32bppPArgb)) {
            using (var g = Graphics.FromImage(b)) {
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                var a = new ImageAttributes();
                a.SetWrapMode(WrapMode.TileFlipXY);
                g.DrawImage(src, new Rectangle(0, 0, w, h), 0, 0, W, H, GraphicsUnit.Pixel, a);
            }
            using (var s = b.Clone(new Rectangle(0, 0, w, h), PixelFormat.Format32bppArgb)) { return From(s); }
        }
    }
    public Img Crop(int x0, int y0, int x1, int y1) {
        var c = new Img(x1 - x0, y1 - y0);
        for (int y = y0; y < y1; ++y) Array.Copy(P, y * W + x0, c.P, (y - y0) * c.W, c.W);
        return c;
    }
}

public static class Art {
    static int R(int c) { return (c >> 16) & 255; }
    static int G(int c) { return (c >> 8) & 255; }
    static int B(int c) { return c & 255; }
    static int Rgb(double r, double g, double b) {
        return unchecked((int)0xFF000000) | Clamp(r) << 16 | Clamp(g) << 8 | Clamp(b);
    }
    static int Clamp(double v) { return v < 0 ? 0 : v > 255 ? 255 : (int)Math.Round(v); }
    static double Luma(int c) { return 0.299 * R(c) + 0.587 * G(c) + 0.114 * B(c); }
    static double Dist(int c, int p) {
        double r = R(c) - R(p), g = G(c) - G(p), b = B(c) - B(p);
        return Math.Sqrt(r * r + g * g + b * b);
    }

    static double Noise(int x, int y) {
        unchecked {
            uint h = (uint)(x * 374761393 + y * 668265263);
            h = (h ^ (h >> 13)) * 1274126177u;
            return ((h ^ (h >> 16)) & 1023) / 1023.0;
        }
    }

    // the smoothest light patch of a size in a rectangle: plain paper
    public static Img CleanPaper(Img img, int x0, int y0, int x1, int y1, int w, int h) {
        double best = double.MaxValue; int bx = x0, by = y0;
        for (int y = y0; y + h <= y1; y += 6) for (int x = x0; x + w <= x1; x += 6) {
            double s = 0, s2 = 0, red = 0; int n = 0;
            for (int j = y; j < y + h; j += 2) for (int i = x; i < x + w; i += 2) {
                int c = img.P[j * img.W + i]; double l = Luma(c); s += l; s2 += l * l; ++n;
                if (R(c) - B(c) > 45) ++red;
            }
            double mean = s / n, score = s2 / n - mean * mean + red * 50 + Math.Max(0, 215 - mean) * 20;
            if (score < best) { best = score; bx = x; by = y; }
        }
        return img.Crop(bx, by, bx + w, by + h);
    }

    // the mean paper colour of a clean patch
    public static int Mean(Img img, int x0, int y0, int x1, int y1) {
        double r = 0, g = 0, b = 0; int n = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int c = img.P[y * img.W + x]; r += R(c); g += G(c); b += B(c); ++n;
        }
        return Rgb(r / n, g / n, b / n);
    }

    // pixels of the rectangle unlike the paper (or, fill: everything between a
    // column's first and last such pixel - the white letters inside a stroke)
    public static void MaskInk(Img img, bool[] mask, int x0, int y0, int x1, int y1, int paper, double far, bool fill) {
        for (int x = x0; x < x1; ++x) {
            int first = -1, last = -1;
            for (int y = y0; y < y1; ++y) {
                if (Dist(img.P[y * img.W + x], paper) > far) {
                    mask[y * img.W + x] = true;
                    if (first < 0) first = y;
                    last = y;
                }
            }
            if (fill && first >= 0) for (int y = first; y <= last; ++y) mask[y * img.W + x] = true;
        }
    }

    // pale pink (the selected button's glow), too close to paper for MaskInk
    public static void MaskRed(Img img, bool[] mask, int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int c = img.P[y * img.W + x];
            if (R(c) - G(c) > 24) mask[y * img.W + x] = true;
        }
    }

    public static void Dilate(bool[] mask, int w, int h, int radius) {
        var src = (bool[])mask.Clone();
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            if (!src[y * w + x]) continue;
            for (int dy = -radius; dy <= radius; ++dy) for (int dx = -radius; dx <= radius; ++dx) {
                int nx = x + dx, ny = y + dy;
                if (nx >= 0 && ny >= 0 && nx < w && ny < h) mask[ny * w + nx] = true;
            }
        }
    }

    // masked pixels: the mean of the unmasked around them, plus the grain of a
    // clean patch of paper
    public static void Inpaint(Img img, bool[] mask, Img grain, double near) {
        int w = img.W, h = img.H;
        double mr = 0, mg = 0, mb = 0;
        foreach (int c in grain.P) { mr += R(c); mg += G(c); mb += B(c); }
        int mean = Rgb(mr / grain.P.Length, mg / grain.P.Length, mb / grain.P.Length);
        var sum = new double[(w + 1) * (h + 1), 4];
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            int c = img.P[y * w + x];
            // (only paper around counts: a branch or the sun beside the hole would tint it)
            double[] v = mask[y * w + x] || Dist(c, mean) > near ? new double[] { 0, 0, 0, 0 } : new double[] { R(c), G(c), B(c), 1 };
            for (int k = 0; k < 4; ++k)
                sum[(y + 1) * (w + 1) + x + 1, k] = v[k] + sum[y * (w + 1) + x + 1, k] + sum[(y + 1) * (w + 1) + x, k]
                    - sum[y * (w + 1) + x, k];
        }
        var result = (int[])img.P.Clone();
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            if (!mask[y * w + x]) continue;
            for (int rad = 24; ; rad *= 2) {
                int ax = Math.Max(0, x - rad), bx = Math.Min(w, x + rad + 1), ay = Math.Max(0, y - rad), by = Math.Min(h, y + rad + 1);
                Func<int, double> box = k => sum[by * (w + 1) + bx, k] - sum[ay * (w + 1) + bx, k]
                    - sum[by * (w + 1) + ax, k] + sum[ay * (w + 1) + ax, k];
                double n = box(3);
                if (n < 30 && rad < 2000) continue;
                // the paper's grain as noise: a tiled patch showed its pattern
                double t = (Noise(x, y) - 0.5) * 9 + (Noise(x / 3 + 977, y / 3) - 0.5) * 7;
                result[y * w + x] = Rgb(box(0) / n + t, box(1) / n + t, box(2) / n + t);
                break;
            }
        }
        img.P = result;
    }

    // a brush stroke as a sprite: the lettering's columns replaced by the
    // stroke's own from [d0,d1) (there and back), then alpha from how unlike
    // the paper each pixel is; light marks enclosed by ink (the blossom) stay
    public static Img Sprite(Img src, int x0, int y0, int x1, int y1, int tx0, int tx1, int d0, int d1, int paper,
                             int ink) {
        var c = src.Crop(x0, y0, x1, y1);
        int span = d1 - d0;
        // (two copies of the donor half a period apart, cross-faded: no visible repeat)
        for (int x = tx0; x < tx1; ++x) {
            int k = (x - tx0) % span, m = (k + span / 2) % span;
            double w = 1.0 - Math.Abs(2.0 * k / span - 1.0);
            for (int y = y0; y < y1; ++y) {
                int p = src.P[y * src.W + d0 + k], q = src.P[y * src.W + d0 + m];
                c.P[(y - y0) * c.W + x - x0] = Rgb(R(p) * w + R(q) * (1 - w), G(p) * w + G(q) * (1 - w), B(p) * w + B(q) * (1 - w));
            }
        }
        double full = Dist(ink, paper) * 0.85;
        var alpha = new double[c.W * c.H];
        for (int i = 0; i < alpha.Length; ++i)
            alpha[i] = Math.Max(0, Math.Min(1, (Dist(c.P[i], paper) - 18) / (full - 18)));
        var outside = new bool[alpha.Length];
        var queue = new Queue<int>();
        Action<int> push = i => { if (!outside[i] && alpha[i] < 0.5) { outside[i] = true; queue.Enqueue(i); } };
        for (int x = 0; x < c.W; ++x) { push(x); push((c.H - 1) * c.W + x); }
        for (int y = 0; y < c.H; ++y) { push(y * c.W); push(y * c.W + c.W - 1); }
        while (queue.Count > 0) {
            int i = queue.Dequeue(), x = i % c.W, y = i / c.W;
            if (x > 0) push(i - 1); if (x < c.W - 1) push(i + 1);
            if (y > 0) push(i - c.W); if (y < c.H - 1) push(i + c.W);
        }
        for (int i = 0; i < alpha.Length; ++i) {
            double a = alpha[i];
            int p = c.P[i];
            if (a < 0.5 && !outside[i]) { c.P[i] = p | unchecked((int)0xFF000000); continue; }
            if (a <= 0.02) { c.P[i] = 0; continue; }
            int q = Rgb((R(p) - (1 - a) * R(paper)) / a, (G(p) - (1 - a) * G(paper)) / a, (B(p) - (1 - a) * B(paper)) / a);
            c.P[i] = (q & 0xFFFFFF) | Clamp(a * 255) << 24;
        }
        // (faint specks of the drawing behind go, and the two ends fade: the
        // crop's edges showed as a pale box round a stroke)
        for (int y = 0; y < c.H; ++y) for (int x = 0; x < c.W; ++x) {
            int p = c.P[y * c.W + x];
            int a = (p >> 24) & 255;
            int edge = Math.Min(Math.Min(x, c.W - 1 - x), Math.Min(y * 3, (c.H - 1 - y) * 3));
            if (a < 60) a = 0;
            if (edge < 14) a = a * edge / 14;
            c.P[y * c.W + x] = (p & 0xFFFFFF) | a << 24;
        }
        return c;
    }

    public static byte[] Rgba(Img img) {
        var o = new byte[img.P.Length * 4];
        for (int i = 0; i < img.P.Length; ++i) {
            int c = img.P[i];
            o[i * 4] = (byte)R(c); o[i * 4 + 1] = (byte)G(c); o[i * 4 + 2] = (byte)B(c);
            o[i * 4 + 3] = (byte)((c >> 24) & 255);
        }
        return o;
    }

    static FontFamily Family(string name) {
        try { return new FontFamily(name); } catch (ArgumentException) { return null; }
    }

    // a handwritten glyph atlas, em px tall: Ink Free for Latin, Segoe Print
    // for Cyrillic, Yu Gothic UI for the rest
    public static byte[] Font(int[] codepoints, float em, out int cellH, out int count) {
        var latin = Family("Ink Free") ?? Family("Segoe Print") ?? Family("Segoe UI");
        var cyr = Family("Segoe Print") ?? Family("Segoe UI");
        var other = Family("Yu Gothic UI Semibold") ?? Family("Yu Gothic UI") ?? Family("Meiryo UI") ?? Family("MS Gothic");
        Array.Sort(codepoints);
        cellH = (int)Math.Ceiling(em * 1.45f);
        float baseline = em * 1.05f;
        var table = new MemoryStream();
        var alpha = new MemoryStream();
        var tw = new BinaryWriter(table);
        count = 0;
        var format = (StringFormat)StringFormat.GenericTypographic.Clone();
        format.FormatFlags |= StringFormatFlags.MeasureTrailingSpaces;
        foreach (int cp in codepoints) {
            var family = cp < 0x250 ? latin : (cp >= 0x400 && cp < 0x500) ? cyr : other;
            float size = family == cyr ? em * 0.82f : em;
            var style = family.IsStyleAvailable(FontStyle.Bold) ? FontStyle.Bold | FontStyle.Italic : FontStyle.Italic;
            if (!family.IsStyleAvailable(style)) style = FontStyle.Regular;
            using (var font = new Font(family, size, style, GraphicsUnit.Pixel))
            using (var bmp = new Bitmap((int)(em * 2), cellH, PixelFormat.Format32bppArgb))
            using (var g = Graphics.FromImage(bmp)) {
                g.Clear(Color.Black);
                g.TextRenderingHint = TextRenderingHint.AntiAlias;
                string s = char.ConvertFromUtf32(cp);
                int advance = cp == 0x20 ? (int)Math.Round(em * 0.28f)
                                         : (int)Math.Ceiling(g.MeasureString(s, font, 1000, format).Width);
                if (advance < 1) advance = 1;
                float ascent = size * family.GetCellAscent(style) / family.GetEmHeight(style);
                g.DrawString(s, font, Brushes.White, em * 0.12f, baseline - ascent, format);
                int width = Math.Min(bmp.Width, advance + (int)(em * 0.35f));
                tw.Write((uint)cp); tw.Write((uint)alpha.Length); tw.Write((ushort)width); tw.Write((ushort)advance);
                for (int y = 0; y < cellH; ++y)
                    for (int x = 0; x < width; ++x) alpha.WriteByte(bmp.GetPixel(x, y).R);
                ++count;
            }
        }
        alpha.WriteTo(table);
        return table.ToArray();
    }

    public static void Write(string path, string[] names, int[] widths, int[] heights, byte[][] data) {
        using (var f = new BinaryWriter(File.Create(path))) {
            f.Write(Encoding.ASCII.GetBytes("B2A1"));
            f.Write((uint)names.Length);
            uint offset = (uint)(8 + names.Length * 28);
            for (int i = 0; i < names.Length; ++i) {
                var n = new byte[12];
                Encoding.ASCII.GetBytes(names[i]).CopyTo(n, 0);
                f.Write(n); f.Write((uint)widths[i]); f.Write((uint)heights[i]); f.Write(offset); f.Write((uint)data[i].Length);
                offset += (uint)((data[i].Length + 3) & ~3);
            }
            for (int i = 0; i < names.Length; ++i) {
                f.Write(data[i]);
                for (int pad = data[i].Length; (pad & 3) != 0; ++pad) f.Write((byte)0);
            }
        }
    }
}
'@

$resolve = { param($p) $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($p) }
$Menu = & $resolve $Menu; $Popup = & $resolve $Popup; $Text = & $resolve $Text; $Out = & $resolve $Out
foreach ($p in $Menu, $Popup) { if (-not (Test-Path -LiteralPath $p)) { throw "Gambar desain tidak ada: $p" } }

# ---- latar: tombol, tulisan versi dan teks petunjuk dihapus
$menuImg = [Img]::Load($Menu)
if ($menuImg.W -ne 1672 -or $menuImg.H -ne 941) { $menuImg = $menuImg.Scaled(1672, 941) }
$grain = [Art]::CleanPaper($menuImg, 520, 90, 800, 640, 90, 60)
$paper = [Art]::Mean($grain, 0, 0, $grain.W, $grain.H)

# tombol (merah: Start game; gelap: Exit, sapuannya paling panjang tanpa teks)
$red = [Art]::Sprite($menuImg, 50, 176, 566, 274, 162, 392, 394, 462, $paper, [int]0xFFA00C10)
$dark = [Art]::Sprite($menuImg, 45, 474, 482, 558, 160, 250, 262, 420, $paper, [int]0xFF262626)

$mask = New-Object 'bool[]' ($menuImg.W * $menuImg.H)
foreach ($r in @(@(50,174,566,276), @(44,278,508,370), @(44,374,494,466), @(44,472,484,560))) {
    [Art]::MaskInk($menuImg, $mask, $r[0], $r[1], $r[2], $r[3], $paper, 42, $true)
}
[Art]::MaskInk($menuImg, $mask, 20, 16, 348, 58, $paper, 60, $false)
[Art]::Dilate($mask, $menuImg.W, $menuImg.H, 3)
[Art]::Inpaint($menuImg, $mask, $grain, 45)
# teks petunjuk (putih) di atas pita gelap kanan bawah
$hint = New-Object 'bool[]' ($menuImg.W * $menuImg.H)
$band = [Art]::Mean($menuImg, 1215, 888, 1245, 924)
for ($y = 888; $y -lt 926; $y++) { for ($x = 1248; $x -lt 1645; $x++) {
    $c = $menuImg.P[$y * $menuImg.W + $x]
    if (((($c -shr 16) -band 255) + (($c -shr 8) -band 255) + ($c -band 255)) -gt 390) { $hint[$y * $menuImg.W + $x] = $true }
} }
[Art]::Dilate($hint, $menuImg.W, $menuImg.H, 2)
[Art]::Inpaint($menuImg, $hint, $menuImg.Crop(1215, 888, 1245, 924), 60)
$bg = $menuImg.Scaled(1280, 720)

# ---- kartu popup tanpa judul, tombol dan baris Batal
$card = [Img]::Load($Popup)
if ($card.W -ne 492 -or $card.H -ne 257) { $card = $card.Scaled(492, 257) }
$cardGrain = $grain.Scaled(60, 40)
$cardPaper = [Art]::Mean($card, 395, 120, 420, 180)
$cm = New-Object 'bool[]' ($card.W * $card.H)
[Art]::MaskInk($card, $cm, 116, 16, 380, 68, $cardPaper, 75, $true)
[Art]::MaskInk($card, $cm, 62, 82, 434, 198, $cardPaper, 55, $true)
[Art]::MaskInk($card, $cm, 92, 200, 402, 244, $cardPaper, 45, $true)
[Art]::MaskRed($card, $cm, 56, 76, 440, 200)
[Art]::Dilate($cm, $card.W, $card.H, 3)
# (the card's own paper colour, the menu's grain)
[Art]::Inpaint($card, $cm, $cardGrain, 40)

# ---- font
$source = [System.IO.File]::ReadAllText($Text, [System.Text.Encoding]::UTF8)
$set = New-Object 'System.Collections.Generic.HashSet[int]'
for ($c = 0x20; $c -le 0x7E; ++$c) { [void]$set.Add($c) }
foreach ($m in [regex]::Matches($source, '"((?:[^"\\]|\\.)*)"')) {
    foreach ($ch in $m.Groups[1].Value.ToCharArray()) {
        if (-not [char]::IsSurrogate($ch)) { [void]$set.Add([int]$ch) }
    }
}
[void]$set.Add(0x2014)  # em dash
$codepoints = New-Object 'int[]' $set.Count
$set.CopyTo($codepoints)
$h1 = 0; $n1 = 0; $h2 = 0; $n2 = 0; $h3 = 0; $n3 = 0
$font1 = [Art]::Font($codepoints, 33, [ref]$h1, [ref]$n1)  # tombol
$font2 = [Art]::Font($codepoints, 24, [ref]$h2, [ref]$n2)  # versi, Batal, pesan
$font3 = [Art]::Font($codepoints, 39, [ref]$h3, [ref]$n3)  # judul popup

$redS = $red.Scaled([int]($red.W * 1280 / 1672), [int]($red.H * 1280 / 1672))
$darkS = $dark.Scaled([int]($dark.W * 1280 / 1672), [int]($dark.H * 1280 / 1672))
$cardS = $card.Scaled(640, 334)
New-Item -ItemType Directory -Force -Path (Split-Path $Out) | Out-Null
[Art]::Write($Out,
    [string[]]@('bg', 'red', 'dark', 'card', 'font1', 'font2', 'font3'),
    [int[]]@($bg.W, $redS.W, $darkS.W, $cardS.W, $h1, $h2, $h3),
    [int[]]@($bg.H, $redS.H, $darkS.H, $cardS.H, $n1, $n2, $n3),
    [byte[][]]@([Art]::Rgba($bg), [Art]::Rgba($redS), [Art]::Rgba($darkS), [Art]::Rgba($cardS), $font1, $font2, $font3))

if ($Preview) {
    $Preview = & $resolve $Preview
    New-Item -ItemType Directory -Force $Preview | Out-Null
    $bg.ToBitmap().Save((Join-Path $Preview 'bg.png'))
    $redS.ToBitmap().Save((Join-Path $Preview 'red.png'))
    $darkS.ToBitmap().Save((Join-Path $Preview 'dark.png'))
    $cardS.ToBitmap().Save((Join-Path $Preview 'card.png'))
}
"menu art: $Out ($((Get-Item -LiteralPath $Out).Length) byte; red $($redS.W)x$($redS.H), dark $($darkS.W)x$($darkS.H))"
