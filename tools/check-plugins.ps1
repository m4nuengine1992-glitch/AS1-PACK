# Laedt jedes VST3 einzeln in einem eigenen Prozess der DAW, spielt es an, oeffnet das Fenster und schreibt auf, was passiert.
# powershell -ExecutionPolicy Bypass -File tools\check-plugins.ps1 [-Only UVI] [-Seconds 60] [-AtOnce 3]
param([string] $Exe = "$PSScriptRoot\..\out\AS1 PACK 64 Bit.exe", [string] $Folder = "C:\Program Files\Common Files\VST3",
      [string] $Out = "$PSScriptRoot\..\out\plugin-pruefung", [string] $Only = "", [int] $Seconds = 60, [int] $AtOnce = 3)

$Exe = (Resolve-Path $Exe).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$waiting = New-Object System.Collections.Queue
Get-ChildItem $Folder -Recurse -Filter *.vst3 | Where-Object { $_.FullName -notmatch "\.vst3\\" -and $_.Name -like "*$Only*" } | ForEach-Object { $waiting.Enqueue($_) }
$running = @()

while ($waiting.Count -gt 0 -or $running.Count -gt 0) {
    while ($waiting.Count -gt 0 -and $running.Count -lt $AtOnce) {
        $file = $waiting.Dequeue()
        $report = Join-Path $Out ($file.BaseName + ".txt")
        $process = Start-Process $Exe -PassThru -ArgumentList "--check-plugin", "`"$($file.FullName)`"", "`"$report`"", "`"$(Join-Path $Out ($file.BaseName + '.png'))`""
        $null = $process.Handle # sonst fehlt spaeter der ExitCode
        $running += [pscustomobject] @{ Name = $file.BaseName; Report = $report; Process = $process; Start = Get-Date }
    }

    Start-Sleep -Milliseconds 200
    $still = @()

    foreach ($job in $running) {
        $late = ((Get-Date) - $job.Start).TotalSeconds -gt $Seconds
        if (-not $job.Process.HasExited -and -not $late) { $still += $job; continue }
        $lines = @(if (Test-Path $job.Report) { Get-Content $job.Report -Encoding UTF8 })
        $last = if ($lines.Count) { $lines[-1].Trim() } else { "kein Bericht" }

        if (-not $job.Process.HasExited) { $job.Process.Kill(); $result = "HAENGT   nach: $last" }
        elseif ($job.Process.ExitCode -ne 0) { $result = "ABSTURZ  0x{0:X8} nach: {1}" -f $job.Process.ExitCode, $last }
        elseif ($lines -match "FEHLER") { $result = "FEHLER   " + (($lines -match "FEHLER")[0]).Trim() }
        elseif (-not ($lines -match "GEFUNDEN")) { $result = "NICHTS GEFUNDEN" }
        else { $result = "ok       " + ((($lines -match "MIT NOTE|OFFEN|BEREIT") | ForEach-Object { $_ -replace "^\s*\d+ ms\s+", "" }) -join " | ") }

        "{0,-32} {1}" -f $job.Name, $result
    }

    $running = $still
}
