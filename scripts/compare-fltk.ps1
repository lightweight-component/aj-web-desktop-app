# PowerShell 7. 两个宿主共享同一份页面、运行时和配置目录，不能并发启动。
param(
    [ValidateRange(1,100)][int]$Rounds = 6,
    [string]$Directory = "$PSScriptRoot/../dist/compare",
    [string]$Output = "$PSScriptRoot/../build/fltk-comparison.csv"
)
$ErrorActionPreference = 'Stop'
$Directory = (Resolve-Path $Directory).Path
New-Item -ItemType Directory -Force (Split-Path -Parent ([IO.Path]::GetFullPath($Output))) | Out-Null
if ((Get-FileHash "$Directory/runtime/xul.dll").Hash -ne 'D0F9123747EB2C669CD5906097D451A786B5D3309B405B71BDCEA52A0D6AB919') {
    throw 'Unexpected UXP build'
}

function Measure-AjHost([string]$Backend, [int]$Round) {
    $exe = Get-Item "$Directory/aj-$Backend.exe"
    $p = [Diagnostics.Process]::new()
    $p.StartInfo.FileName = $exe.FullName
    $p.StartInfo.WorkingDirectory = $Directory
    $p.StartInfo.UseShellExecute = $false
    $p.StartInfo.CreateNoWindow = $true
    $p.StartInfo.RedirectStandardOutput = $true
    $p.StartInfo.RedirectStandardError = $true
    $started = $false
    $lines = @()
    try {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $started = $p.Start()
        $err = $p.StandardError.ReadToEndAsync()
        do {
            $read = $p.StandardOutput.ReadLineAsync()
            if (!$read.Wait([int][math]::Max(1,15000-$clock.ElapsedMilliseconds))) {
                throw "$Backend startup timeout $lines"
            }
            $line = $read.Result
            if ($null -eq $line) { throw "$Backend exited before ready $lines $($err.Result)" }
            $lines += $line
        } until ($line -eq 'PASS: page script updated document.title')
        $ready = $clock.Elapsed.TotalMilliseconds
        $tail = $p.StandardOutput.ReadToEndAsync()
        Start-Sleep -Seconds 3
        $privateWS = (Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "IDProcess=$($p.Id)").WorkingSetPrivate
        $samples = foreach ($i in 1..10) {
            $p.Refresh()
            if ($p.HasExited) { throw "$Backend exited during sampling" }
            [pscustomobject]@{Working=$p.WorkingSet64; Commit=$p.PrivateMemorySize64}
            Start-Sleep -Milliseconds 200
        }
        $p.Refresh()
        if (!$p.MainWindowHandle -or $p.MainWindowTitle -ne 'AJ HTML ready') { throw "$Backend window missing" }
        $row = [pscustomobject]@{
            Round = $Round
            Backend = $Backend
            ExeBytes = $exe.Length
            ReadyMs = [math]::Round($ready,2)
            WorkingMiB = [math]::Round(($samples | Measure-Object Working -Average).Average / 1MB,2)
            PrivateWorkingMiB = if ($privateWS) { [math]::Round($privateWS / 1MB,2) }
            PrivateCommitMiB = [math]::Round(($samples | Measure-Object Commit -Average).Average / 1MB,2)
            PeakWorkingMiB = [math]::Round($p.PeakWorkingSet64 / 1MB,2)
        }
        if (!$p.CloseMainWindow() -or !$p.WaitForExit(5000)) { throw "$Backend close timed out" }
        if ($p.ExitCode -ne 0 -or $tail.Result -notmatch 'Done') { throw "$Backend shutdown error $($tail.Result) $($err.Result)" }
        $row
    } finally {
        if ($started -and !$p.HasExited) {
            [void]$p.CloseMainWindow()
            if (!$p.WaitForExit(3000)) { $p.Kill() }
        }
        $p.Dispose()
    }
}

# 第 0 轮预热。每次启动新进程，交替顺序减少文件缓存与后台任务的影响。
$rows = foreach ($round in 0..$Rounds) {
    $order = if ($round % 2) { 'win32','fltk' } else { 'fltk','win32' }
    foreach ($backend in $order) {
        $row = Measure-AjHost $backend $round
        Write-Host ($row | ConvertTo-Json -Compress)
        if ($round -gt 0) { $row }
    }
}
$rows | Export-Csv -Path $Output -Encoding utf8
