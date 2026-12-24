# Runs "Play MP4DX.bat" against a local copy of the release. Usage: test-updater.ps1 <dist folder> <release folder>
param([string]$Dist, [string]$Release)
$ErrorActionPreference = 'Stop'

$game = Join-Path $env:RUNNER_TEMP 'MP4 DX (test) & more'
$source = Join-Path $env:RUNNER_TEMP 'release-test'
Copy-Item $Dist $game -Recurse
Copy-Item $Release $source -Recurse
$env:MP4DX_NO_START = '1'
$env:MP4DX_UPDATE_URL = 'file:///' + $source.Replace('\', '/')

function Invoke-Update {
    Push-Location $game
    $out = & cmd.exe /d /c 'Play MP4DX.bat' 2>&1 | Out-String
    Pop-Location
    Write-Host $out
    return $out
}
function Assert($ok, $what) {
    if (-not $ok) { throw "FAILED: $what" }
    Write-Host "ok: $what"
}

$exe = "$game\partyboard.exe"
$good = (Get-FileHash "$Dist\partyboard.exe").Hash
$build = Get-Content "$Dist\build.txt"

Assert ((Invoke-Update) -match 'newest build') 'an up-to-date build is left alone'

# An older build with a user file next to it
Set-Content "$game\build.txt" 'old'
Set-Content $exe 'old game'
Set-Content "$game\my.iso" 'mine'
Remove-Item "$game\res" -Recurse
Assert ((Invoke-Update) -match 'Updated') 'an older build is updated'
Assert ((Get-FileHash $exe).Hash -eq $good) 'the game was replaced'
Assert ((Get-Content "$game\build.txt") -eq $build) 'build.txt was replaced'
Assert (Test-Path "$game\res\logo.png") 'missing files came back'
Assert ((Get-Content "$game\my.iso") -eq 'mine') 'other files were kept'

# A damaged download must not be installed
Set-Content "$game\build.txt" 'old'
Set-Content $exe 'old game'
Set-Content "$source\latest.txt" ("$build " + ('0' * 64))
Assert ((Invoke-Update) -match 'did not work') 'a damaged download is refused'
Assert ((Get-Content $exe) -eq 'old game') 'the old game is still there'

# No connection
Remove-Item "$source\latest.txt"
Assert ((Invoke-Update) -match 'Could not reach') 'the game still starts offline'
