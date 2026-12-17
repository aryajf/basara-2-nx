<#
Fase 1: verifikasi dan ekstrak disc Sengoku Basara 2 Heroes (RBSJ08) di Windows.

    powershell -ExecutionPolicy Bypass -File tools\extract-disc.ps1 `
        -Iso "C:\path\Sengoku Basara 2 Heroes.iso" -Out output

Mengunduh Dolphin portable (rilis 2609) ke <Out>\dolphin bila belum ada, lalu:
  1. DolphinTool header  -> pastikan Game ID RBSJ08
  2. DolphinTool verify  -> cek hash tree partisi (catat CRC32/SHA-1)
  3. DolphinTool extract -g -> <Out>\disc (sys\main.dol, files\...)
Ruang kosong yang dibutuhkan: sekitar 4,1 GB untuk folder disc.
#>
param(
    [Parameter(Mandatory = $true)][string]$Iso,
    [Parameter(Mandatory = $true)][string]$Out,
    # disc2 untuk versi terjemahan (Indonesia) yang dipilih di menu awal
    [string]$Name = 'disc',
    [switch]$SkipVerify
)
$ErrorActionPreference = 'Stop'
# A relative -Out (output) is taken from the current PowerShell location.
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)

$dolphinVersion = '2609'
$tool = Join-Path $Out 'dolphin\Dolphin-x64\DolphinTool.exe'
New-Item -ItemType Directory -Force $Out | Out-Null

if (-not (Test-Path $tool)) {
    $archive = Join-Path $Out "dolphin-$dolphinVersion-x64.7z"
    Write-Host "== unduh Dolphin $dolphinVersion"
    Invoke-WebRequest -Uri "https://dl.dolphin-emu.org/releases/$dolphinVersion/dolphin-$dolphinVersion-x64.7z" -OutFile $archive
    $sevenZip = (Get-Command 7z -ErrorAction SilentlyContinue).Source
    if (-not $sevenZip) { $sevenZip = 'C:\Program Files\7-Zip\7z.exe' }
    if (-not (Test-Path $sevenZip)) { throw '7-Zip tidak ditemukan: pasang 7-Zip lalu ulangi' }
    & $sevenZip x -y "-o$(Join-Path $Out 'dolphin')" $archive | Out-Null
}

Write-Host '== header'
$header = & $tool header -i $Iso
$header | ForEach-Object { Write-Host "   $_" }
if (-not ($header -match 'Game ID: RBSJ08')) { throw 'Ini bukan Sengoku Basara 2 Heroes (RBSJ08)' }

if (-not $SkipVerify) {
    Write-Host '== verify (beberapa menit)'
    $verify = & $tool verify -u (Join-Path $Out 'dolphin-user') -i $Iso
    $verify | ForEach-Object { Write-Host "   $_" }
    $verify | Set-Content -Encoding utf8 (Join-Path $Out 'verify.txt')
    if (-not ($verify -match 'Problems Found: No')) { throw 'Dolphin menemukan masalah pada dump ini' }
    # Redump RVL-RBSJ-0-JPN: CRC32 64bec0c5, SHA-1 819b180e1df65dc942a5d8d06990369d77a7af69.
    # Dump yang di-scrub (area kosong berisi nol) punya hash lain tapi tetap utuh.
}

$disc = Join-Path $Out $Name
if (Test-Path (Join-Path $disc 'sys\main.dol')) {
    Write-Host "== disc sudah diekstrak: $disc"
} else {
    Write-Host "== ekstrak partisi game ke $disc"
    & $tool extract -g -q -i $Iso -o $disc
    $data = Join-Path $disc 'DATA'
    if (Test-Path $data) {
        Get-ChildItem -Force $data | Move-Item -Destination $disc
        Remove-Item $data
    }
}

$sha = (Get-FileHash -Algorithm SHA256 (Join-Path $disc 'sys\main.dol')).Hash.ToLower()
Write-Host "   main.dol SHA-256: $sha"
if ($sha -ne 'df624991eccb323613f05604032246d71b065e3d5459a20010e1920cd7f3b316') {
    Write-Warning 'main.dol berbeda dari versi yang sudah diuji'
}
Write-Host "Selesai. Di WSL: tools/build-basara.sh /mnt/$($disc.Substring(0,1).ToLower())/$($disc.Substring(3).Replace('\','/'))"
