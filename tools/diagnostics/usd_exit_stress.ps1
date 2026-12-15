<#
.SYNOPSIS
  Stress test for exit-time hangs of the command-line renderer on a large USD stage.

.DESCRIPTION
  Generates a stage with many prims from a small fixture (or uses -Scene), then runs the
  renderer many times, several at once, each with a timeout. A process that outlives the
  timeout is a hang: it is dumped with cdb when -Cdb is given, then terminated.
  Not part of the test suite; the run is long. CPU only.

.EXAMPLE
  . .\prism_env.ps1
  .\tools\diagnostics\usd_exit_stress.ps1 -Exe build\RelWithDebInfo\PrismRT.exe -Runs 4000 -Parallel 8
#>
param(
    [Parameter(Mandatory)] [string] $Exe,
    [int] $Runs = 4000,
    [int] $Parallel = 8,
    [int] $TimeoutSec = 60,
    [int] $Prims = 30000,
    [string] $Scene = '',
    [string] $Camera = '/World/Camera',
    [string] $OutDir = (Join-Path ([IO.Path]::GetTempPath()) 'usd_exit_stress'),
    [string] $Cdb = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
New-Item -ItemType Directory -Force $OutDir | Out-Null
$Exe = (Resolve-Path $Exe).Path

if (-not $Scene) {
    $fixture = Join-Path $repo 'tests/strict/strict_texture_missing.usda'
    $Scene = Join-Path $OutDir "stage_$Prims.usda"
    if (-not (Test-Path $Scene)) {
        $text = Get-Content -Raw $fixture
        $bulk = New-Object System.Text.StringBuilder
        [void]$bulk.AppendLine('    def Scope "Bulk"')
        [void]$bulk.AppendLine('    {')
        for ($i = 0; $i -lt $Prims; $i++) { [void]$bulk.AppendLine("        def Xform `"X$i`" {}") }
        [void]$bulk.AppendLine('    }')
        $index = $text.LastIndexOf('}')
        [IO.File]::WriteAllText($Scene, $text.Substring(0, $index) + $bulk.ToString() + $text.Substring($index))
    }
}

$active = @{}
$started = 0; $finished = 0; $hangs = 0; $failures = 0
$log = Join-Path $OutDir 'stress.log'
function Stop-Run($entry) { try { $entry.Process.Kill() } catch {} }
function Write-Log($text) { try { Add-Content $log $text } catch {} }
$lastReported = 0
while ($finished -lt $Runs) {
    while ($started -lt $Runs -and $active.Count -lt $Parallel) {
        $id = $started++
        $png = Join-Path $OutDir "run_$id.png"
        $err = Join-Path $OutDir "run_$id.err.txt"
        $args = "--scene `"$Scene`" --camera $Camera --width 32 --height 32 --spp 2 --adaptive-threshold 0 --device cpu --no-progress --output `"$png`""
        $p = Start-Process -FilePath $Exe -ArgumentList $args -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $OutDir "run_$id.out.txt") -RedirectStandardError $err
        $null = $p.Handle
        $active[$id] = @{ Process = $p; Start = Get-Date; Png = $png; Err = $err }
    }
    Start-Sleep -Milliseconds 50
    foreach ($id in @($active.Keys)) {
        $e = $active[$id]; $p = $e.Process
        if ($p.HasExited) {
            if ($p.ExitCode -ne 0) { $failures++; "run $id exit $($p.ExitCode)" | ForEach-Object { Write-Log $_ } }
            else { Remove-Item $e.Png, $e.Err, (Join-Path $OutDir "run_$id.out.txt") -ErrorAction SilentlyContinue }
            $active.Remove($id); $finished++
        }
        elseif (((Get-Date) - $e.Start).TotalSeconds -gt $TimeoutSec) {
            $hangs++
            "run $id HANG pid $($p.Id)" | ForEach-Object { Write-Log $_ }
            if ($Cdb) { & $Cdb -p $p.Id -pv -c ".dump /ma $(Join-Path $OutDir "hang_$id.dmp");~*k 60;q" *> (Join-Path $OutDir "hang_$id.stacks.txt") }
            Stop-Run $e
            $active.Remove($id); $finished++
        }
    }
    if ($finished -ge $lastReported + 200) { $lastReported = $finished; Write-Log "progress $finished/$Runs hangs=$hangs failures=$failures" }
}
$summary = "DONE runs=$Runs hangs=$hangs failures=$failures"
Write-Log $summary
Write-Output $summary
if ($hangs -gt 0) { exit 2 } elseif ($failures -gt 0) { exit 1 }
