# PowerShell 7 + Zig 0.13.0。传入已解压的官方 FLTK 1.4.5 源码，依赖不写入仓库。
param(
    [Parameter(Mandatory)][string]$FltkSource,
    [string]$Zig = 'zig',
    [string]$CMake = 'cmake',
    [string]$Ninja = 'ninja',
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
$compiler = (Get-Command $Zig -CommandType Application).Source
$generator = (Get-Command $CMake -CommandType Application).Source
$builder = (Get-Command $Ninja -CommandType Application).Source
$source = (Resolve-Path $FltkSource).Path
if ((Get-Content -LiteralPath "$source/fltk_version.dat" -Raw).Trim() -ne '1.4.5') {
    throw 'Windows 8.1 builds require FLTK 1.4.5 exactly.'
}
$target = 'x86-windows.win8_1-gnu'
$windowsFlags = @('-DWINVER=0x0603','-D_WIN32_WINNT=0x0603')
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    if ((Get-FileHash runtime/win32/xul.dll).Hash -ne 'D0F9123747EB2C669CD5906097D451A786B5D3309B405B71BDCEA52A0D6AB919') {
        throw 'Unexpected UXP build. Verify the ABI first.'
    }
    $build = (New-Item -Type Directory -Force build/fltk-x86-win81).FullName
    $out = (New-Item -Type Directory -Force dist/compare).FullName
    $cc = $compiler.Replace('\','/')
    $ar = "$build/zig-ar.cmd".Replace('\','/')
    ('@"' + $compiler + '" ar %*') | Set-Content $ar -Encoding ascii
    @"
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)
set(CMAKE_C_COMPILER "$cc" cc -target $target)
set(CMAKE_CXX_COMPILER "$cc" c++ -target $target)
set(CMAKE_AR "$ar")
set(CMAKE_RANLIB "")
set(CMAKE_RC_COMPILER "$cc")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_CXX_ARCHIVE_FINISH "")
set(CMAKE_C_ARCHIVE_FINISH "")
"@ | Set-Content "$build/zig.cmake" -Encoding utf8NoBOM
    $options = @(
        '-G','Ninja',"-DCMAKE_MAKE_PROGRAM=$builder","-DCMAKE_TOOLCHAIN_FILE=$build/zig.cmake",
        '-DCMAKE_BUILD_TYPE=Release',
        "-DCMAKE_C_FLAGS=$windowsFlags","-DCMAKE_CXX_FLAGS=$windowsFlags",
        '-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections',
        '-DFLTK_BUILD_TEST=OFF','-DFLTK_BUILD_GL=OFF','-DFLTK_BUILD_FLUID=OFF',
        '-DFLTK_BUILD_FLTK_OPTIONS=OFF','-DFLTK_BUILD_FORMS=OFF','-DFLTK_OPTION_PRINT_SUPPORT=OFF',
        '-DFLTK_OPTION_SVG=OFF','-DFLTK_GRAPHICS_GDIPLUS=OFF'
    )
    # Zig 的预处理探测可能输出名为 "-" 的临时文件，限制在构建目录内。
    Push-Location $build
    try {
        & $generator -S $source -B $build @options
        if ($LASTEXITCODE) { throw 'FLTK configuration failed' }
    } finally {
        Pop-Location
    }
    if (!(Select-String -LiteralPath "$build/CMakeCache.txt" -Pattern '^FLTK_VERSION:STRING=1\.4\.5$' -Quiet)) {
        throw 'Configured FLTK version must be 1.4.5.'
    }
    & $builder -C $build -j 5 fltk
    if ($LASTEXITCODE) { throw 'FLTK build failed' }

    # 保持两侧编译选项相同，只有 FLTK 组引入窗口库及所需的系统导入库。
    $common = $windowsFlags + @('-fno-exceptions','-fno-rtti',
        '-O2','-DNDEBUG','-s','-ffunction-sections','-fdata-sections','-Wall',
        'src/windows/main.cpp','-luser32','-lshlwapi','-lgdi32')
    & $compiler c++ -std=c++17 -target $target @common -o "$build/aj-win32.exe"
    if ($LASTEXITCODE) { throw 'Win32 link failed' }
    $extra = @('-DAJ_FLTK',"-I$build","-I$source","$build/lib/libfltk.a",'-lwinspool','-lcomctl32',
        '-lws2_32','-lshell32','-lole32','-luuid','-lcomdlg32','-ladvapi32')
    & $compiler c++ -std=c++17 -target $target @common @extra -o "$build/aj-fltk.exe"
    if ($LASTEXITCODE) { throw 'FLTK link failed' }
    Copy-Item "$build/aj-win32.exe","$build/aj-fltk.exe" $out -Force
    Copy-Item web/index.html $out -Force
    foreach ($pair in @(@('runtime/win32','runtime'),@('web/vendor','vendor'))) {
        $dest = New-Item -Type Directory -Force (Join-Path $out $pair[1])
        Get-ChildItem -LiteralPath $pair[0] -File | Where-Object Name -ne '.gitkeep' |
            Copy-Item -Destination $dest.FullName -Force
    }
    if ($Test) {
        foreach ($backend in 'win32','fltk') {
            & "$out/aj-$backend.exe" --test
            if ($LASTEXITCODE) { throw "$backend interaction test failed" }
        }
    }
} finally {
    Pop-Location
}
