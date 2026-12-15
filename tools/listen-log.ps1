<#
Terima log basara2-nx dari Switch lewat Wi-Fi (UDP), opsional.

Runtime libdol-nx mengirim setiap baris log ke PC yang alamatnya ditulis di
sdmc:/switch/basara2-nx/system/config/loghost.txt (isi satu baris, misalnya: 192.168.1.10).
Berguna kalau konsol hang: log di kartu SD bisa hilang, log UDP sudah terkirim.

    powershell -ExecutionPolicy Bypass -File tools\listen-log.ps1 [-Port 5555] [-Out switch-log.txt]

Windows Firewall mungkin perlu mengizinkan UDP masuk di port ini.
#>
param(
    [int]$Port = 5555,
    [string]$Out = "switch-log-$(Get-Date -Format 'yyyyMMdd-HHmmss').txt"
)
$ErrorActionPreference = 'Stop'

$addresses = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -notlike '127.*' -and $_.IPAddress -notlike '169.254.*' } |
    ForEach-Object { $_.IPAddress }
Write-Host "Tulis salah satu alamat ini ke sdmc:/switch/basara2-nx/system/config/loghost.txt: $($addresses -join ', ')"
Write-Host "Mendengarkan UDP port $Port, log disimpan ke $Out (Ctrl+C untuk berhenti)"

$client = New-Object System.Net.Sockets.UdpClient($Port)
$remote = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)
try {
    while ($true) {
        $bytes = $client.Receive([ref]$remote)
        $line = [System.Text.Encoding]::UTF8.GetString($bytes).TrimEnd("`r", "`n")
        Write-Host $line
        Add-Content -Path $Out -Value $line -Encoding utf8
    }
} finally {
    $client.Close()
}
