<#
.SYNOPSIS
  Builds and installs the pbrt-v4 and Mitsuba 3 scene plugins (usd-pbrt,
  usd-mitsuba) against PrismRT's OpenUSD. tools/build_scene_plugins.py does the
  same on macOS, Linux and Windows and can fetch the pinned commits. Both
  install the licence files the wheel and the packages need
  (share/licenses/<name>).

.DESCRIPTION
  The plugins are OpenUSD file format plugins: once their plugInfo.json folder
  is on PXR_PLUGINPATH_NAME, USD (usdview, Hydra) and the PrismRT CLI open
  .pbrt and .xml scenes. PrismRT does not link them; nothing else in the build
  needs them.

  The versions come from tools/deps.json ("scene_plugins"). Each plugin is
  built from a source checkout (with its external/core submodule initialised)
  that must be at the commit named there, into its own versioned prefix:

    <Root>\usd-pbrt-<version>-<commit prefix>
    <Root>\usd-mitsuba-<version>-<commit prefix>

  The folder to put on PXR_PLUGINPATH_NAME is
  <prefix>\plugin\usd\usdPbrt\resources (usdMitsuba for the other). Set
  PRISM_USD_PBRT_ROOT and PRISM_USD_MITSUBA_ROOT to the prefixes in the
  ignored prism_local_env.ps1 and prism_env.ps1 does the rest.

  The dependency roots default to the PRISM_* variables of
  prism_local_env.ps1 and to the prefixes tools/build_deps_local.ps1 makes.

.EXAMPLE
  . .\prism_local_env.ps1
  ./tools/build_scene_plugins.ps1 -PbrtSource ..\usd-pbrt -MitsubaSource ..\usd-mitsuba -WorkDir <work dir>
#>
param(
    [string] $PbrtSource = "",
    [string] $MitsubaSource = "",
    # Build trees; can be deleted afterwards.
    [string] $WorkDir = "C:\b\scene-plugins",
    # Where the versioned prefixes go (default: the parent of -WorkDir).
    [string] $Root = "",
    [string] $UsdRoot = $env:PRISM_USD_ROOT,
    [string] $OpenSubdivRoot = $env:PRISM_OPENSUBDIV_ROOT,
    [string] $MaterialXRoot = $env:PRISM_MATERIALX_ROOT,
    # oneTBB root (with lib\cmake\tbb); default: three levels above PRISM_TBB_REDIST.
    [string] $TbbRoot = "",
    # The image libraries' prefix with OpenColorIO (default PRISM_IMAGE_DEPS_PREFIX).
    [string] $OcioRoot = $env:PRISM_IMAGE_DEPS_PREFIX,
    # Optional prefix with zlib, to read .ply.gz meshes (default: the image libraries' prefix).
    [string] $ZlibRoot = "",
    [string] $Config = "RelWithDebInfo",
    [int] $Jobs = 8,
    # Skip the commit check (a checkout that is not at the pinned commit).
    [switch] $AllowOtherCommit
)
$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "deps.psm1") -Force
$plugins = (Get-PrismDeps).scene_plugins
if (-not $Root) {
    if (-not $PSBoundParameters.ContainsKey("WorkDir")) { throw "Pass -Root (where the prefixes go) or -WorkDir." }
    $Root = Split-Path -Parent ([IO.Path]::GetFullPath($WorkDir))
}
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
Set-PrismBuildPathTrim -WorkDir $WorkDir
Set-PrismParallelCompile -Jobs $Jobs
$Root = [IO.Path]::GetFullPath($Root)
if (-not $UsdRoot) { throw "Pass -UsdRoot or set PRISM_USD_ROOT (. .\prism_local_env.ps1)." }
if (-not $TbbRoot -and $env:PRISM_TBB_REDIST) {
    $TbbRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $env:PRISM_TBB_REDIST))
}
if (-not $OcioRoot) { throw "Pass -OcioRoot or set PRISM_IMAGE_DEPS_PREFIX (the image libraries' prefix)." }
if (-not $ZlibRoot) { $ZlibRoot = $OcioRoot }
# The dependency prefixes' headers reach the plugins through OpenUSD's inline code (__FILE__).
foreach ($depRoot in @($UsdRoot, $OpenSubdivRoot, $MaterialXRoot, $TbbRoot, $OcioRoot, $ZlibRoot)) {
    if ($depRoot) {
        $trim = [IO.Path]::GetFullPath($depRoot).TrimEnd('\')
        $env:CL = ("/d1trimfile:{0}\ {1}" -f $trim, $env:CL).Trim()
    }
}

function Build-Plugin([string] $name, [string] $source, [string] $dirName) {
    if (-not $source) { return }
    $source = [IO.Path]::GetFullPath($source)
    $pin = $plugins.$name
    if (-not (Test-Path -LiteralPath (Join-Path $source "external\core\CMakeLists.txt"))) {
        throw "$source has no external/core: run 'git submodule update --init' there."
    }
    $head = (& git -C $source rev-parse HEAD).Trim()
    if ($head -ne $pin.commit -and -not $AllowOtherCommit) {
        throw "$source is at $head; tools/deps.json pins $name at $($pin.commit)."
    }
    $prefix = Join-Path $Root ("{0}-{1}-{2}" -f $dirName, $pin.version, $pin.commit.Substring(0, 7))
    $build = Join-Path $WorkDir $dirName
    $cmakeArgs = @("-S", $source, "-B", $build, "-G", "Visual Studio 17 2022", "-A", "x64",
        "-DBUILD_TESTING=OFF", "-Dpxr_DIR=$UsdRoot")
    if ($OpenSubdivRoot) { $cmakeArgs += "-DOpenSubdiv_DIR=$OpenSubdivRoot/lib/cmake/OpenSubdiv" }
    if ($MaterialXRoot) { $cmakeArgs += "-DMaterialX_DIR=$MaterialXRoot/lib/cmake/MaterialX" }
    if ($TbbRoot) { $cmakeArgs += "-DTBB_DIR=$TbbRoot/lib/cmake/tbb" }
    $prefixPath = @($OcioRoot) | Where-Object { $_ -and (Test-Path -LiteralPath $_) }
    if ($prefixPath) { $cmakeArgs += "-DCMAKE_PREFIX_PATH=$($prefixPath -join ';')" }
    if ($ZlibRoot -and (Test-Path -LiteralPath (Join-Path $ZlibRoot "include\zlib.h"))) {
        $cmakeArgs += "-DZLIB_ROOT=$ZlibRoot"
    }
    & cmake @cmakeArgs
    if ($LASTEXITCODE) { throw "${name}: configure failed" }
    & cmake --build $build --config $Config --parallel $Jobs
    if ($LASTEXITCODE) { throw "${name}: build failed" }
    & cmake --install $build --config $Config --prefix $prefix
    if ($LASTEXITCODE) { throw "${name}: install failed" }
    # share\licenses\<plug-in>: the plugin's licence files and its core's
    # (core-<name>), which the wheel and the packages ship.
    $plugin = if ($name -eq "usd_pbrt") { "usdPbrt" } else { "usdMitsuba" }
    $licenses = Join-Path $prefix "share\licenses\$plugin"
    New-Item -ItemType Directory -Force -Path $licenses | Out-Null
    if (-not (Test-Path -LiteralPath (Join-Path $source "LICENSE"))) { throw "${name}: $source has no LICENSE" }
    foreach ($file in @("LICENSE", "NOTICE")) {
        $path = Join-Path $source $file
        if (Test-Path -LiteralPath $path) { Copy-Item -LiteralPath $path -Destination (Join-Path $licenses $file) -Force }
    }
    # The core's vendored libraries (third_party): every LICENSE* file there,
    # and the notices that only their headers carry.
    $core = Join-Path $source "external\core"
    $files = @("LICENSE", "NOTICE")
    $thirdParty = Join-Path $core "third_party"
    if (Test-Path -LiteralPath $thirdParty) {
        $files += Get-ChildItem -LiteralPath $thirdParty -Recurse -File -Filter "LICENSE*" |
            ForEach-Object { $_.FullName.Substring($core.Length + 1) } | Sort-Object
    }
    foreach ($file in $files) {
        $path = Join-Path $core $file
        if (Test-Path -LiteralPath $path) {
            Copy-Item -LiteralPath $path -Destination (Join-Path $licenses ("core-" + $file.Replace("\", "-"))) -Force
        }
    }
    foreach ($notice in @(
            @("third_party\tinyply\tinyply.h", "/*", " */", "third_party-tinyply-LICENSE"),
            @("third_party\tinyexr\tinyexr.h", "// TinyEXR contains some OpenEXR code", "// End of OpenEXR license",
              "third_party-tinyexr-OpenEXR-LICENSE"))) {
        $header = Join-Path $core $notice[0]
        if (-not (Test-Path -LiteralPath $header)) { continue }
        $lines = [IO.File]::ReadAllLines($header)
        $start = -1; $end = -1
        for ($i = 0; $i -lt $lines.Length; $i++) {
            if ($start -lt 0) { if ($lines[$i].StartsWith($notice[1])) { $start = $i } }
            elseif ($lines[$i].StartsWith($notice[2])) { $end = $i; break }
        }
        if ($end -lt 0) { throw "${header}: no licence notice between '$($notice[1])' and '$($notice[2])'" }
        $text = ($lines[$start..$end] -join "`n") + "`n"
        [IO.File]::WriteAllText((Join-Path $licenses ("core-" + $notice[3])), $text, (New-Object Text.UTF8Encoding $false))
    }
    Write-Host "  ${name}: $prefix"
}

Build-Plugin "usd_pbrt" $PbrtSource "usd-pbrt"
Build-Plugin "usd_mitsuba" $MitsubaSource "usd-mitsuba"
Write-Host "Set PRISM_USD_PBRT_ROOT / PRISM_USD_MITSUBA_ROOT (prism_local_env.ps1) to these prefixes."
