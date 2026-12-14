# Font menu setting (L+R+Minus+Plus) untuk empat bahasanya: setiap karakter
# yang dipakai teks menu (string di switch/basara2-nx/native/basara2_menu_text.inc,
# ditambah ASCII) dirender dari font Windows yang mencakup Latin, Kirilik dan
# Jepang (Yu Gothic UI), lalu ditulis sebagai atlas alpha 8-bit di
# switch/basara2-nx/native/basara2_menu_font.inc - dikompilasi ke NRO.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-menu-font.ps1
#
# tools/build-basara.sh menjalankannya sendiri (lewat interop WSL) bila teks
# menu lebih baru dari atlasnya. Hasilnya tidak di-commit (.gitignore): isinya
# glyph font milik Microsoft, dirender di PC yang mem-build. Tanpa atlas, menu
# memakai font konsol libnx (ASCII saja: bahasa Jepang dan Rusia tampil "?").
param(
    [string]$Text = (Join-Path $PSScriptRoot '..\switch\basara2-nx\native\basara2_menu_text.inc'),
    [string]$Out = (Join-Path $PSScriptRoot '..\switch\basara2-nx\native\basara2_menu_font.inc'),
    [string]$Fonts = 'Yu Gothic UI Semibold|Yu Gothic UI|Meiryo UI|MS Gothic',
    [single]$EmPixels = 15,
    [int]$CellHeight = 18,
    [int]$Baseline = 14
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Text;

public static class MenuFontMaker {
    public static string Make(string fonts, float emPx, int cellH, int baseline, int[] codepoints, out string used) {
        FontFamily family = null;
        used = null;
        foreach (string name in fonts.Split('|')) {
            try { family = new FontFamily(name); used = name; break; } catch (ArgumentException) { }
        }
        if (family == null) throw new Exception("none of these fonts is installed: " + fonts);
        Array.Sort(codepoints);
        var glyphs = new StringBuilder();
        var alpha = new StringBuilder();
        int offset = 0, count = 0;
        using (var font = new Font(family, emPx, FontStyle.Regular, GraphicsUnit.Pixel)) {
            float ascent = emPx * family.GetCellAscent(FontStyle.Regular) / family.GetEmHeight(FontStyle.Regular);
            var format = (StringFormat)StringFormat.GenericTypographic.Clone();
            format.FormatFlags |= StringFormatFlags.MeasureTrailingSpaces;
            foreach (int cp in codepoints) {
                string s = char.ConvertFromUtf32(cp);
                using (var bitmap = new Bitmap(64, cellH, PixelFormat.Format32bppArgb))
                using (var g = Graphics.FromImage(bitmap)) {
                    g.Clear(Color.Black);
                    g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
                    SizeF size = g.MeasureString(s, font, 1000, format);
                    int advance = (int)Math.Round(size.Width);
                    if (cp == 0x20) advance = (int)Math.Round(emPx * 0.3f);
                    if (advance < 1) advance = 1;
                    g.DrawString(s, font, Brushes.White, 0.0f, baseline - ascent, format);
                    int width = Math.Min(63, advance + 1);
                    for (int y = 0; y < cellH; ++y) {
                        for (int x = 0; x < width; ++x) {
                            alpha.Append(bitmap.GetPixel(x, y).R).Append(',');
                        }
                        alpha.Append('\n');
                    }
                    glyphs.AppendFormat("    {{0x{0:X}, {1}, {2}, {3}}},\n", cp, offset, width, Math.Min(255, advance + 1));
                    offset += width * cellH;
                    ++count;
                }
            }
        }
        var output = new StringBuilder();
        output.Append("// Made by tools/make-menu-font.ps1 from basara2_menu_text.inc: do not edit, do not commit\n");
        output.AppendFormat("// ({0} glyphs of {1}, {2} px, rendered on the PC that built this).\n", count, used, emPx);
        output.AppendFormat("constexpr int kMenuFontHeight = {0};\n", cellH);
        output.Append("constexpr MenuGlyph kMenuGlyphs[] = {\n").Append(glyphs).Append("};\n");
        output.Append("constexpr uint8_t kMenuGlyphAlpha[] = {\n").Append(alpha).Append("};\n");
        return output.ToString();
    }
}
'@

$Text = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Text)
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$source = [System.IO.File]::ReadAllText($Text, [System.Text.Encoding]::UTF8)
$set = New-Object 'System.Collections.Generic.HashSet[int]'
for ($c = 0x20; $c -le 0x7E; ++$c) { [void]$set.Add($c) }
foreach ($m in [regex]::Matches($source, '"((?:[^"\\]|\\.)*)"')) {
    $s = $m.Groups[1].Value
    for ($i = 0; $i -lt $s.Length; ++$i) {
        if ([char]::IsHighSurrogate($s[$i]) -and $i + 1 -lt $s.Length) {
            [void]$set.Add([char]::ConvertToUtf32($s[$i], $s[$i + 1])); ++$i
        } else {
            [void]$set.Add([int]$s[$i])
        }
    }
}
$codepoints = New-Object 'int[]' $set.Count
$set.CopyTo($codepoints)
$used = $null
$inc = [MenuFontMaker]::Make($Fonts, $EmPixels, $CellHeight, $Baseline, $codepoints, [ref]$used)
[System.IO.File]::WriteAllText($Out, $inc, (New-Object System.Text.UTF8Encoding $false))
$info = Get-Item -LiteralPath $Out
"menu font: $($info.FullName) ($($codepoints.Count) glyphs of $used, $($info.Length) byte)"
