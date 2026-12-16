<#
.SYNOPSIS
  Logs the state of Microsoft Defender on a Windows CI runner and, only when
  real-time protection is on, excludes the build folders from scanning.

.DESCRIPTION
  Real-time scanning inspects every file the compilers, linkers and archivers
  write, which slows the builds. When it is on, the checkout
  (GITHUB_WORKSPACE) and RUNNER_TEMP, which holds the dependency prefixes,
  their builds and the outputs (tools/ci/set_windows_paths.ps1), are added
  as exclusions; any other state is only logged. The runner is discarded
  after the job, so the exclusions end with it. A runner without Defender,
  or one that refuses the query, only logs that.
#>
$ErrorActionPreference = "Stop"
try {
    $status = Get-MpComputerStatus
} catch {
    Write-Host "Microsoft Defender status not available: $($_.Exception.Message)"
    exit 0
}
$status | Select-Object AMServiceEnabled, AntivirusEnabled, RealTimeProtectionEnabled, OnAccessProtectionEnabled,
    IoavProtectionEnabled, BehaviorMonitorEnabled, AMRunningMode | Format-List | Out-String | Write-Host
if (-not $status.RealTimeProtectionEnabled) {
    Write-Host "Real-time protection is off: nothing to exclude."
    exit 0
}
$paths = @($env:GITHUB_WORKSPACE, $env:RUNNER_TEMP) | Where-Object { $_ } | ForEach-Object { [IO.Path]::GetFullPath($_) }
Write-Host "Real-time protection is on: excluding $($paths -join ', ')"
Add-MpPreference -ExclusionPath $paths
Write-Host "Excluded paths now: $((Get-MpPreference).ExclusionPath -join ', ')"
