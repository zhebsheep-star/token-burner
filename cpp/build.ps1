param([string]$Toolchain = $env:MINGW_BIN, [switch]$Test)
$ErrorActionPreference = 'Stop'
$oldPath = $env:Path
Push-Location $PSScriptRoot
try {
    if (-not $Toolchain -and -not (Get-Command g++.exe -ErrorAction SilentlyContinue)) {
        $Toolchain = Join-Path $PSScriptRoot '..\..\tools\w64devkit\v2.12.1\w64devkit\bin'
    }
    if ($Toolchain) { $env:Path = "$Toolchain;$env:Path" }
    foreach ($tool in 'g++.exe','windres.exe') {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            throw "Install MinGW-w64 and pass -Toolchain <bin directory>. Missing $tool"
        }
    }
    windres.exe app.rc -O coff -o app.res
    if ($LASTEXITCODE) { throw "Resource compiler failed" }
    g++.exe -std=c++17 -O2 -Wall -Wextra -municode -mwindows -DUNICODE -D_UNICODE -static -s `
        -o TokenBurner.exe main.cpp app.res -lwinhttp -lgdiplus -lgdi32 -luser32 `
        -lole32 -luuid -lcomctl32 -lcomdlg32 -ldwmapi
    if ($LASTEXITCODE) { throw "Compiler failed" }
    foreach ($mode in 'render-test','smoke','ui-test') {
        $process = Start-Process -FilePath "$PSScriptRoot\TokenBurner.exe" -ArgumentList "--$mode" `
            -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode) { throw "$mode failed ($($process.ExitCode))" }
    }
    Get-Content render.txt,smoke.txt
    Copy-Item -LiteralPath TokenBurner.exe -Destination ..\TokenBurner.exe -Force
    Copy-Item -LiteralPath render.png -Destination ..\preview\ui-v3.png -Force
    Write-Host 'Built TokenBurner.exe and preview/ui-v3.png'
    if ($Test) {
        g++.exe -std=c++17 -Wall -Wextra -DUNICODE -D_UNICODE -static -s ../tests/engine.cpp `
            -o engine-tests.exe -lwinhttp -lgdiplus -lgdi32 -luser32 -lole32 -luuid
        if ($LASTEXITCODE) { throw "Engine test build failed" }
        Set-Location ..
        python tests/run_native.py
        if ($LASTEXITCODE) { throw "Native tests failed" }
        python -m unittest discover -s tests -v
        if ($LASTEXITCODE) { throw "CLI tests failed" }
    }
} finally {
    $env:Path = $oldPath
    Pop-Location
}
