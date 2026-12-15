# Latar menu utama (menu sebelum splash) dari gambar apa pun: gambar utuh,
# setinggi layar dan rata kanan (tokohnya di kanan), kolom kiri warna kertas
# untuk daftar menu, dan logo gambar dipindah ke pojok kiri bawah layar - tidak
# ada yang terpotong. Disimpan sebagai piksel RGBA8 mentah 1280x720 (baris atas
# dulu), yang dibaca switch/basara2-nx/native/basara2_portmenu.cpp
# (WiinxBootMenu) dari sdmc:/switch/basara2-nx/main-menu.rgba.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-menu-art.ps1
#
# Bawaan: main-menu.jpg di root repo -> switch\basara2-nx\main-menu.rgba, lalu
# disalin tools/build-basara.sh --stage ke folder game di SD (bersama
# main-menu.mp3 sebagai musik). Keduanya tidak di-commit (.gitignore).
param(
    [string]$Source = $(if (Test-Path (Join-Path $PSScriptRoot '..\main-menu.png')) { Join-Path $PSScriptRoot '..\main-menu.png' } else { Join-Path $PSScriptRoot '..\main-menu.jpg' }),
    [string]$Out = (Join-Path $PSScriptRoot '..\switch\basara2-nx\main-menu.rgba'),
    [int]$Width = 1280,
    [int]$Height = 720,
    # logo di gambar sumber (bagian dari lebar/tinggi): main-menu.jpg bawaan
    [double]$LogoX = 0.04, [double]$LogoY = 0.735, [double]$LogoW = 0.25, [double]$LogoH = 0.23
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
public static class MenuArtPixels {
    // GDI+ 32bppArgb sits in memory as B,G,R,A; the Switch side wants R,G,B,A
    public static byte[] BgraToRgba(byte[] bgra, int width, int height, int stride) {
        byte[] rgba = new byte[width * height * 4];
        for (int y = 0; y < height; ++y) {
            int s = y * stride, d = y * width * 4;
            for (int x = 0; x < width; ++x, s += 4, d += 4) {
                rgba[d] = bgra[s + 2];
                rgba[d + 1] = bgra[s + 1];
                rgba[d + 2] = bgra[s];
                rgba[d + 3] = 255;
            }
        }
        return rgba;
    }
}
'@

$Source = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Source)
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if (-not (Test-Path -LiteralPath $Source)) { throw "Gambar sumber tidak ada: $Source" }

$image = [System.Drawing.Image]::FromFile($Source)
try {
    # gambar utuh setinggi layar, rata KANAN (tokohnya tetap di kanan); kolom
    # kiri warna kertas rata-rata dengan peralihan halus; logo di kiri bawah
    # gambar (LogoX/LogoY/LogoW/LogoH, bagian dari lebar/tinggi gambar)
    # dipindah ke pojok kiri bawah layar dan tempat asalnya ditutup kertas
    $fitW = [int][Math]::Round($image.Width * $Height / $image.Height)
    $fitX = [Math]::Max(0, $Width - $fitW)
    $scale = $Height / $image.Height
    # gambar 16:9 (main-menu.png): sudah berisi tokoh di kanan dan logo di kiri
    # bawah, cukup diskalakan ke layar
    $plainFit = $fitX -le 2
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $attributes = New-Object System.Drawing.Imaging.ImageAttributes
            $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)
            if ($plainFit) {
                $graphics.DrawImage($image, (New-Object System.Drawing.Rectangle 0, 0, $Width, $Height),
                    0, 0, $image.Width, $image.Height, [System.Drawing.GraphicsUnit]::Pixel, $attributes)
            } else {
            $graphics.DrawImage($image, (New-Object System.Drawing.Rectangle $fitX, 0, $fitW, $Height),
                0, 0, $image.Width, $image.Height, [System.Drawing.GraphicsUnit]::Pixel, $attributes)
            # warna kertas: rata-rata kertas terang di kiri atas gambar
            $r = 0; $g = 0; $bl = 0; $count = 0
            for ($y = 20; $y -lt 220; $y += 4) {
                for ($x = $fitX + 60; $x -lt $fitX + 340; $x += 4) {
                    $c = $bitmap.GetPixel($x, $y); $r += $c.R; $g += $c.G; $bl += $c.B; $count++
                }
            }
            $paper = [System.Drawing.Color]::FromArgb(255, [int]($r / $count), [int]($g / $count), [int]($bl / $count))
            $solid = New-Object System.Drawing.SolidBrush $paper
            # logo: dipotong dulu dari gambar, tempat asalnya ditutup kertas
            $lx = [int]($image.Width * $LogoX); $ly = [int]($image.Height * $LogoY)
            $lw = [int]($image.Width * $LogoW); $lh = [int]($image.Height * $LogoH)
            $dw = [int]($lw * $scale); $dh = [int]($lh * $scale)
            $logo = New-Object System.Drawing.Bitmap $dw, $dh, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
            $lg = [System.Drawing.Graphics]::FromImage($logo)
            $lg.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $lg.DrawImage($image, (New-Object System.Drawing.Rectangle 0, 0, $dw, $dh), $lx, $ly, $lw, $lh,
                [System.Drawing.GraphicsUnit]::Pixel)
            $lg.Dispose()
            # kertas polos dari kiri sampai melewati tempat asal logo, lalu
            # peralihan ke tekstur gambar sebelum tokohnya
            $plain = $fitX + [int](($lx + $lw) * $scale) + 24
            $graphics.FillRectangle($solid, 0, 0, $plain, $Height)
            $fade = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.Point $plain, 0),
                (New-Object System.Drawing.Point ($plain + 140), 0), $paper, ([System.Drawing.Color]::FromArgb(0, $paper))
            $graphics.FillRectangle($fade, $plain, 0, 140, $Height)
            $fade.Dispose()
            # tepi potongan logo memudar ke kertas (18 px)
            $feather = 18
            for ($y = 0; $y -lt $dh; $y++) {
                for ($x = 0; $x -lt $dw; $x++) {
                    $edge = [Math]::Min([Math]::Min($x, $dw - 1 - $x), [Math]::Min($y, $dh - 1 - $y))
                    if ($edge -lt $feather) {
                        $c = $logo.GetPixel($x, $y)
                        $logo.SetPixel($x, $y, [System.Drawing.Color]::FromArgb([int](255 * $edge / $feather), $c.R, $c.G, $c.B))
                    }
                }
            }
            $solid.Dispose()
            $graphics.DrawImage($logo, 16, ($Height - $dh - 12), $dw, $dh)
            $logo.Dispose()
            }
        } finally { $graphics.Dispose() }
        $rect = New-Object System.Drawing.Rectangle 0, 0, $Width, $Height
        $data = $bitmap.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
            [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $bgra = New-Object byte[] ($data.Stride * $Height)
            [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bgra, 0, $bgra.Length)
            $rgba = [MenuArtPixels]::BgraToRgba($bgra, $Width, $Height, $data.Stride)
        } finally { $bitmap.UnlockBits($data) }
        New-Item -ItemType Directory -Force -Path (Split-Path $Out) | Out-Null
        [System.IO.File]::WriteAllBytes($Out, $rgba)
    } finally { $bitmap.Dispose() }
} finally { $image.Dispose() }

$info = Get-Item -LiteralPath $Out
"menu art: $($info.FullName) ($Width x $Height RGBA, $($info.Length) byte; gambar $fitW x $Height di x=$fitX)"
