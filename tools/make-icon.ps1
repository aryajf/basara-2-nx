# Ikon NRO (gambar di homebrew menu) dari gambar apa pun: dipotong persegi di
# tengah, diubah ke 256x256, disimpan sebagai JPEG baseline - format yang
# diharapkan elf2nro/hbmenu.
#
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1 -Source gambar.png
#
# Bawaan: cover-art.jpg di root repo -> switch\basara2-nx\icon.jpg, yang lalu
# disalin tools/build-basara.sh ke proyek build. Keduanya tidak di-commit
# (.gitignore): cover art adalah gambar milik Capcom.
param(
    [string]$Source = (Join-Path $PSScriptRoot '..\cover-art.jpg'),
    [string]$Out = (Join-Path $PSScriptRoot '..\switch\basara2-nx\icon.jpg'),
    [int]$Size = 256,
    [int]$Quality = 92
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$Source = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Source)
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if (-not (Test-Path -LiteralPath $Source)) { throw "Gambar sumber tidak ada: $Source" }

$image = [System.Drawing.Image]::FromFile($Source)
try {
    # potongan persegi di tengah, lalu diskalakan
    $side = [Math]::Min($image.Width, $image.Height)
    $srcRect = New-Object System.Drawing.Rectangle ([int](($image.Width - $side) / 2)), ([int](($image.Height - $side) / 2)), $side, $side
    $bitmap = New-Object System.Drawing.Bitmap $Size, $Size, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    try {
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
            $graphics.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
            $attributes = New-Object System.Drawing.Imaging.ImageAttributes
            $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)  # tepi tanpa garis gelap
            $destRect = New-Object System.Drawing.Rectangle 0, 0, $Size, $Size
            $graphics.DrawImage($image, $destRect, $srcRect.X, $srcRect.Y, $srcRect.Width, $srcRect.Height,
                [System.Drawing.GraphicsUnit]::Pixel, $attributes)
        } finally { $graphics.Dispose() }

        $codec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq 'image/jpeg' }
        $params = New-Object System.Drawing.Imaging.EncoderParameters 1
        $params.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), ([long]$Quality)
        New-Item -ItemType Directory -Force -Path (Split-Path $Out) | Out-Null
        $bitmap.Save($Out, $codec, $params)
    } finally { $bitmap.Dispose() }
} finally { $image.Dispose() }

$info = Get-Item -LiteralPath $Out
"icon: $($info.FullName) ($Size x $Size, $($info.Length) byte)"
