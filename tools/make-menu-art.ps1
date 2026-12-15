# Latar menu utama (menu sebelum splash) dari gambar apa pun: gambar utuh,
# setinggi layar dan rata kanan, dengan sisa kiri diisi pinggiran gambar itu
# sendiri (diregangkan) - tidak ada yang terpotong, dan kolom kiri kosong untuk
# daftar menu. Disimpan sebagai piksel RGBA8 mentah 1280x720 (baris atas
# dulu), yang dibaca switch/basara2-nx/native/basara2_portmenu.cpp
# (WiinxBootMenu) dari sdmc:/switch/basara2-nx/main-menu.rgba.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-menu-art.ps1
#
# Bawaan: main-menu.jpg di root repo -> switch\basara2-nx\main-menu.rgba, lalu
# disalin tools/build-basara.sh --stage ke folder game di SD (bersama
# main-menu.mp3 sebagai musik). Keduanya tidak di-commit (.gitignore).
param(
    [string]$Source = (Join-Path $PSScriptRoot '..\main-menu.jpg'),
    [string]$Out = (Join-Path $PSScriptRoot '..\switch\basara2-nx\main-menu.rgba'),
    [int]$Width = 1280,
    [int]$Height = 720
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
    $fitW = [int][Math]::Round($image.Width * $Height / $image.Height)
    $fitX = [Math]::Max(0, $Width - $fitW)
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $attributes = New-Object System.Drawing.Imaging.ImageAttributes
            $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)
            if ($fitX -gt 0) {
                # kolom kiri: kertas polos dari kiri atas gambar (seperlima lebar,
                # 60% tinggi: di atas logo yang biasanya di kiri bawah), diregangkan
                # - seperlima kiri penuh ikut membawa logo itu ke kolom (uji 23)
                $strip = [int]($image.Width / 5)
                $graphics.DrawImage($image, (New-Object System.Drawing.Rectangle 0, 0, $fitX, $Height),
                    0, 0, $strip, [int]($image.Height * 0.6), [System.Drawing.GraphicsUnit]::Pixel, $attributes)
            }
            $graphics.DrawImage($image, (New-Object System.Drawing.Rectangle $fitX, 0, $fitW, $Height),
                0, 0, $image.Width, $image.Height, [System.Drawing.GraphicsUnit]::Pixel, $attributes)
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
