<#
.SYNOPSIS
  Exports the work locations of the Windows CI jobs (GITHUB_ENV), derived from
  the runner: everything heavy lives under RUNNER_TEMP, which is on the large
  work drive of a hosted runner.

.DESCRIPTION
  DEPS         dependency prefixes (the cache `path:` entries of windows.yml are
               ${{ runner.temp }}\deps\<name>, so keep the two in step)
  IMAGE_DEPS   the image libraries, under DEPS
  OUT          wheels, package and plugin work files
  WORK         scratch for source trees and build trees
  Outside Actions (no GITHUB_ENV) it prints them, as a dry run.
#>
param(
    [string] $Root = $(if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() })
)
$ErrorActionPreference = "Stop"
$Root = [IO.Path]::GetFullPath($Root).TrimEnd('\')
$values = [ordered]@{
    DEPS       = "$Root\deps"
    IMAGE_DEPS = "$Root\deps\image"
    OUT        = "$Root\out"
    WORK       = "$Root\work"
}
foreach ($k in $values.Keys) {
    if ($env:GITHUB_ENV) { "$k=$($values[$k])" >> $env:GITHUB_ENV } else { "$k=$($values[$k])" }
}
