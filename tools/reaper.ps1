# Runs tools/reaper.lua in REAPER on Windows: reaper.ps1 <make or open> <folder with in.wav>
param($mode, $dir)
$env:LENTE_DIR = (Resolve-Path $dir).Path -replace '\\','/'; $env:LENTE_MODE = $mode; $env:LENTE_FX = 'VST3:Lente'; $log = "$dir/$mode.txt"
$p = Start-Process 'C:\Program Files\REAPER (x64)\reaper.exe' '-nosplash' -PassThru
. $PSScriptRoot/windows.ps1; foreach ($i in 1..60) { Start-Sleep 1; [W]::No($p.Id); if ((Test-Path $log) -and (Select-String 'done|FAIL' $log)) { break } }; Start-Sleep 4
pwsh $PSScriptRoot/screen.ps1 "$dir/reaper-$mode.png"; pwsh $PSScriptRoot/windows.ps1 $p.Id | Select-Object -First 40
Stop-Process $p; Start-Sleep 1; Get-Content $log; if (!(Select-String '^done' $log) -or (Select-String FAIL $log)) { exit 1 }
