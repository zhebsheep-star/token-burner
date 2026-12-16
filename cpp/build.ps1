# Token Burner build script
# usage: powershell -ExecutionPolicy Bypass -File build.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $root

$bin = (Resolve-Path (Join-Path $root '..\..\tools\w64devkit\v2.12.1\w64devkit\bin')).Path
$gpp = Join-Path $bin 'g++.exe'
$windres = Join-Path $bin 'windres.exe'

if (-not (Test-Path $gpp)) {
    Write-Error "no compiler at $gpp (install w64devkit or edit this script)"
}

Write-Host '[1/3] windres...' -ForegroundColor Cyan
& $windres app.rc -O coff -o app.res
if ($LASTEXITCODE -ne 0) { Write-Error 'windres failed' }

Write-Host '[2/3] g++ ...' -ForegroundColor Cyan
& $gpp -std=c++17 -O2 -municode -mwindows -DUNICODE -D_UNICODE `
    -o TokenBurner.exe main.cpp app.res `
    -lwinhttp -lgdiplus -lgdi32 -luser32 -lole32 -luuid -lcomctl32
if ($LASTEXITCODE -ne 0) { Write-Error 'g++ failed' }

Write-Host '[3/3] offscreen self-test...' -ForegroundColor Cyan
Remove-Item render.png, render.txt -ErrorAction SilentlyContinue
$p = Start-Process -FilePath (Join-Path $root 'TokenBurner.exe') -ArgumentList '--render-test' -PassThru -Wait
if ($p.ExitCode -ne 0) { Write-Error "self-test failed exit=$($p.ExitCode)" }
if (Test-Path (Join-Path $root 'render.txt')) {
    Get-Content (Join-Path $root 'render.txt') -Encoding UTF8 | Select-Object -First 1
}

$exe = Get-Item (Join-Path $root 'TokenBurner.exe')
Write-Host ''
Write-Host "OK  $($exe.FullName)" -ForegroundColor Green
Write-Host ("size  {0:N0} bytes" -f $exe.Length)
Pop-Location