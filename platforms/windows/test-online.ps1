# Tests online play without the game: a lobby server and three players on this PC, who create, find and join a room with
# a password, connect, and exchange controller input for a while. The inputs have to arrive the same everywhere.
param([string]$Game, [string]$Server)
$ErrorActionPreference = "Stop"

function Start-Players([string]$Address, [int]$Count, [int]$Frames) {
    $players = @()
    for ($i = 0; $i -lt $Count; $i++) {
        $start = New-Object System.Diagnostics.ProcessStartInfo "$Game\partyboard.exe"
        $start.WorkingDirectory = $Game
        $start.UseShellExecute = $false
        $start.RedirectStandardOutput = $true
        $start.Environment["PARTYBOARD_NET_CHECK"] = "$Address,$Count,$Frames"
        if ($i -eq 0) { $start.Environment["PARTYBOARD_NET_CHECK_HOST"] = "1" }
        $players += [System.Diagnostics.Process]::Start($start)
    }
    $hashes = @()
    foreach ($player in $players) {
        $text = $player.StandardOutput.ReadToEnd()
        if (-not $player.WaitForExit(120000)) { $player.Kill(); throw "A player did not finish" }
        Write-Host $text.Trim()
        if ($player.ExitCode -ne 0) { throw "A player failed ($($player.ExitCode))" }
        if ($text -notmatch "hash ([0-9a-f]+)") { throw "A player did not report" }
        $hashes += $Matches[1]
    }
    if (($hashes | Select-Object -Unique).Count -ne 1) { throw "The players do not agree" }
}

$env:PORT = "8791"
$lobby = Start-Process node -ArgumentList "src/node.js" -WorkingDirectory $Server -PassThru -NoNewWindow
try {
    Start-Sleep 2
    Write-Host "Direct connections"
    Start-Players "ws://127.0.0.1:8791" 3 900
    Write-Host "Through the server"
    $env:PARTYBOARD_NET_TEST_RELAY = "1"
    Start-Players "ws://127.0.0.1:8791" 3 600
    Remove-Item Env:PARTYBOARD_NET_TEST_RELAY
    Write-Host "Bad line"
    $env:PARTYBOARD_NET_TEST_LOSS = "5"
    $env:PARTYBOARD_NET_TEST_LAG = "30"
    Start-Players "ws://127.0.0.1:8791" 2 900
} finally {
    Stop-Process $lobby.Id -Force
}
Write-Host "Online play works."
