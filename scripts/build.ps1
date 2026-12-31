param([string]$Zig = 'zig', [switch]$Test)
$ErrorActionPreference = 'Stop'
$compiler = (Get-Command $Zig -CommandType Application -ErrorAction Stop).Source
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    $hash = (Get-FileHash 'runtime/win32/xul.dll').Hash
    if ($hash -ne 'D0F9123747EB2C669CD5906097D451A786B5D3309B405B71BDCEA52A0D6AB919') {
        throw 'XUL changed. Check interfaces.xpt and the C++ ABI before rebuilding.'
    }
    $out = New-Item -ItemType Directory -Force 'dist/win32'
    & $compiler c++ -std=c++17 -target x86-windows.win8_1-gnu -DWINVER=0x0603 -D_WIN32_WINNT=0x0603 -nostdlib++ -fno-exceptions -fno-rtti -O2 -g0 -Wall src/windows/main.cpp -o "$out/aj.exe" -luser32 -lshlwapi -lgdi32
    if ($LASTEXITCODE) { throw "Build failed ($LASTEXITCODE)" }
    Copy-Item web/index.html,web/vendor $out.FullName -Recurse -Force
    New-Item -ItemType Directory -Force "$out/runtime" | Out-Null
    Get-ChildItem -LiteralPath runtime/win32 -File | Where-Object Name -ne '.gitkeep' |
        Copy-Item -Destination "$out/runtime" -Force
    if ($Test) {
        & "$out/aj.exe" --test
        if ($LASTEXITCODE) { throw "Test failed ($LASTEXITCODE)" }
    }
} finally { Pop-Location }
