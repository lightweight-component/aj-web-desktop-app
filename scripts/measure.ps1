param([int]$Rounds=3)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot -Parent
New-Item -ItemType Directory -Path "$project\build" -Force | Out-Null
$dir=Join-Path $env:TEMP ("aj-measure-"+[guid]::NewGuid())
New-Item -ItemType Directory -Path $dir | Out-Null
Copy-Item "$project\dist\win32\aj.exe" $dir
Copy-Item "$project\web\vendor" $dir -Recurse
Copy-Item "$project\dist\win32\runtime" $dir -Recurse
$page=Get-Content "$project\web\index.html" -Raw -Encoding utf8
$results=foreach($round in 1..$Rounds) {
    foreach($i in 0..2) {
        $n=@(0,4,1000)[($round-1+$i)%3]
        if($n -eq 0) {Copy-Item "$project\web\plain.html" "$dir\index.html" -Force}
        else {$page.Replace('const benchmarkRows = 4;', "const benchmarkRows = $n;") | Set-Content "$dir\index.html" -Encoding utf8}
        $p=[Diagnostics.Process]::new()
        $p.StartInfo.FileName="$dir\aj.exe"
        $p.StartInfo.UseShellExecute=$false
        $p.StartInfo.CreateNoWindow=$true
        $p.StartInfo.RedirectStandardOutput=$true
        $p.StartInfo.RedirectStandardError=$true
        [void]$p.Start()
        $log=$p.StandardOutput.ReadToEndAsync()
        $err=$p.StandardError.ReadToEndAsync()
        try {
            $time=[Diagnostics.Stopwatch]::StartNew()
            do {
                Start-Sleep -Milliseconds 100
                $p.Refresh()
                if ($p.HasExited) {throw $log.Result}
                if ($time.Elapsed.TotalSeconds -gt 14) {throw 'No ready signal'}
            } until ($p.MainWindowTitle -eq 'AJ HTML ready')
            Start-Sleep -Seconds 3
            $id=$p.Id
            $privateWS=(Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "IDProcess=$id").WorkingSetPrivate
            $children=@(Get-CimInstance Win32_Process -Filter "ParentProcessID=$id").Count
            $samples=foreach($k in 1..10) {
                $p.Refresh()
                [pscustomobject]@{WS=$p.WorkingSet64;Private=$p.PrivateMemorySize64}
                Start-Sleep -Milliseconds 200
            }
            $row=[pscustomobject]@{Round=$round;Page=if($n){"Vue$n"}else{'Plain'};WorkingMiB=[math]::Round(($samples | Measure-Object WS -Average).Average/1MB,2);PrivateWorkingMiB=if($privateWS){[math]::Round($privateWS/1MB,2)};PrivateCommitMiB=[math]::Round(($samples | Measure-Object Private -Average).Average/1MB,2);PeakWorkingMiB=[math]::Round($p.PeakWorkingSet64/1MB,2);Children=$children}
        } finally {
            if(!$p.HasExited){[void]$p.CloseMainWindow();if(!$p.WaitForExit(5000)){$p.Kill();throw 'Close timed out'}}
        }
        if($p.ExitCode -ne 0){throw ($log.Result+$err.Result)}
        Write-Host ($row | ConvertTo-Json -Compress)
        $row
        $p.Dispose()
    }
}
$results | Export-Csv "$project\build\memory.csv"
if ((Split-Path $dir -Parent) -eq $env:TEMP -and (Split-Path $dir -Leaf) -like 'aj-measure-*') {Remove-Item -LiteralPath $dir -Recurse -Force}


