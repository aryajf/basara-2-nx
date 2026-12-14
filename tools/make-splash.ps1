# Splash screen NRO dari gambar apa pun: dipotong ke 16:9, diubah ke
# 1280x720, disimpan sebagai piksel RGBA8 mentah (baris atas dulu) - yang
# dibaca switch/basara2-nx/native/basara2_splash.cpp dari
# sdmc:/wii-nx/games/basara2-nx/splash.rgba. Tampil sejak boot (menggantikan
# teks GITHUB | NX-MOD | WII-NX), selama game memuat, dan menggantikan layar
# strap Wii.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-splash.ps1
#   powershell -ExecutionPolicy Bypass -File tools\make-splash.ps1 -Source gambar.png
#
# Bawaan: splashscreen.jpg di root repo -> switch\basara2-nx\splash.rgba, yang
# lalu disalin tools/build-basara.sh --stage ke folder game di SD. Keduanya
# tidak di-commit (.gitignore).
#
# -TopShare: bagian dari kelebihan tinggi yang dibuang di atas (0.5 = tengah);
# 0.3 menjaga helm di gambar bawaan tetap utuh.
param(
    [string]$Source = (Join-Path $PSScriptRoot '..\splashscreen.jpg'),
    [string]$Out = (Join-Path $PSScriptRoot '..\switch\basara2-nx\splash.rgba'),
    [int]$Width = 1280,
    [int]$Height = 720,
    [double]$TopShare = 0.3
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
public static class SplashPixels {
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
    # potongan 16:9 (atau rasio tujuan), lalu diskalakan
    $target = $Width / $Height
    if ($image.Width / $image.Height -gt $target) {
        $cropH = $image.Height
        $cropW = [int][Math]::Round($cropH * $target)
        $cropX = [int](($image.Width - $cropW) / 2)
        $cropY = 0
    } else {
        $cropW = $image.Width
        $cropH = [int][Math]::Round($cropW / $target)
        $cropX = 0
        $cropY = [int](($image.Height - $cropH) * $TopShare)
    }
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
            $graphics.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
            $attributes = New-Object System.Drawing.Imaging.ImageAttributes
            $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)  # tepi tanpa garis gelap
            $destRect = New-Object System.Drawing.Rectangle 0, 0, $Width, $Height
            $graphics.DrawImage($image, $destRect, $cropX, $cropY, $cropW, $cropH,
                [System.Drawing.GraphicsUnit]::Pixel, $attributes)
        } finally { $graphics.Dispose() }

        $rect = New-Object System.Drawing.Rectangle 0, 0, $Width, $Height
        $data = $bitmap.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
            [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $bgra = New-Object byte[] ($data.Stride * $Height)
            [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bgra, 0, $bgra.Length)
            $rgba = [SplashPixels]::BgraToRgba($bgra, $Width, $Height, $data.Stride)
        } finally { $bitmap.UnlockBits($data) }
        New-Item -ItemType Directory -Force -Path (Split-Path $Out) | Out-Null
        [System.IO.File]::WriteAllBytes($Out, $rgba)
    } finally { $bitmap.Dispose() }
} finally { $image.Dispose() }

$info = Get-Item -LiteralPath $Out
"splash: $($info.FullName) ($Width x $Height RGBA, $($info.Length) byte; potongan $cropW x $cropH dari $cropX,$cropY)"
