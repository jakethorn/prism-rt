<#
.SYNOPSIS
  Builds the OpenSubdiv + MaterialX + OpenUSD stack on a development machine
  with the same script the Windows CI uses (tools/ci/build_usd_stack.ps1).

.DESCRIPTION
  Versions come from tools/deps.json. Each component goes to its own versioned
  prefix, so an upgrade never overwrites the stack in use:

    <Root>\opensubdiv-<version>   <Root>\materialx-<version>
    <Root>\openusd-<version>-ocio<OpenColorIO version>

  With -PythonRoot of another Python than deps.json's, the three prefixes and
  the stack's work folder carry a -py<version> suffix (openusd-...-py312).

  Like CI: oneTBB (PXR_FIND_TBB_IN_CONFIG=ON, no legacy TBB headers), Python
  from deps.json, imaging, usdview, MaterialX and OpenColorIO support on,
  RelWithDebInfo. Unlike CI, the .pdb files are kept (pass -StripPdb to drop
  them) and the developer's Python is used as is (pass -InstallPip to install
  the pinned PySide6/PyOpenGL/numpy into it).

  OpenColorIO is the image libraries' (tools/deps.json image_deps), the one
  PrismRT itself links: -OcioRoot, by default PRISM_IMAGE_DEPS_PREFIX, is
  their prefix. OpenUSD only links its import library; at run time PrismRT's
  OpenColorIO DLL from that prefix is the one loaded.

  -UsdOnly rebuilds OpenUSD alone against the existing OpenSubdiv and
  MaterialX prefixes (for an OpenUSD-only change such as adding OpenColorIO).

  -Oidn also builds the optional denoiser, Intel Open Image Denoise (CPU
  device, against the same oneTBB), into <Root>\oidn-<version> with
  tools/ci/build_oidn.ps1; -OidnOnly builds only that.

  -VkOidn also installs vk_oidn, the Vulkan device's denoiser (the prebuilt
  SDK package and the packed prefilter weights), into <Root>\vk_oidn-<version>
  with tools/ci/fetch_vk_oidn.ps1; -VkOidnOnly installs only that.

  -TestSuite also fetches MaterialX's TestSuite materials and the resources they
  read (deps.json materialx_testsuite: a sparse clone at the MaterialX tag) into
  <Root>\materialx-testsuite-<version>, for the material benchmark scenes
  (tools/bench/material_route_scenes.py); -TestSuiteOnly fetches only that.

  Afterwards point cmake/PrismLocalDependencies.cmake and prism_local_env.ps1
  at the printed prefixes (see the .example files).

.EXAMPLE
  ./tools/build_deps_local.ps1 -TbbRoot <deps>\oneapi-tbb-2022.2.0 -WorkDir <deps>\src -OcioRoot <deps>\image-deps-oiio<version>-ocio<version>
  ./tools/build_deps_local.ps1 -DownloadTbb -WorkDir <deps>\src
  ./tools/build_deps_local.ps1 -UsdOnly -TbbRoot <deps>\oneapi-tbb-2022.2.0 -WorkDir <deps>\src-usd
  ./tools/build_deps_local.ps1 -OidnOnly -TbbRoot <deps>\oneapi-tbb-2022.2.0 -WorkDir <deps>\src
  ./tools/build_deps_local.ps1 -VkOidnOnly -WorkDir <deps>\src
  ./tools/build_deps_local.ps1 -TestSuiteOnly -WorkDir <deps>\src
#>
param(
    # oneTBB binary release root (with lib\cmake\tbb). See -DownloadTbb.
    [string] $TbbRoot = "",
    # Clones and build trees; can be deleted afterwards (~20 GB).
    # A short folder of its own, not under a user profile; with it, -Root is required.
    [string] $WorkDir = "C:\b\deps",
    # Where the versioned prefixes go.
    [string] $Root = "",
    # The Python OpenUSD is built against: an install root (or venv) with PySide6 and PyOpenGL.
    # Default: Python of deps.json's version under %LOCALAPPDATA%\Programs\Python. Another
    # version builds into prefixes and a work folder with a -py<version> suffix (-py312).
    [string] $PythonRoot = "",
    [int] $Jobs = 6,
    # Fetch the oneTBB release named in deps.json into <Root>\onetbb-<version>.
    [switch] $DownloadTbb,
    [switch] $InstallPip,
    [switch] $StripPdb,
    # The image libraries' prefix with OpenColorIO (default PRISM_IMAGE_DEPS_PREFIX).
    [string] $OcioRoot = $env:PRISM_IMAGE_DEPS_PREFIX,
    # Rebuild OpenUSD only; OpenSubdiv and MaterialX prefixes must exist.
    [switch] $UsdOnly,
    # Also build Open Image Denoise (the denoiser); -OidnOnly: only that.
    [switch] $Oidn,
    [switch] $OidnOnly,
    # Also install vk_oidn (the Vulkan denoiser); -VkOidnOnly: only that.
    [switch] $VkOidn,
    [switch] $VkOidnOnly,
    # Also fetch the MaterialX TestSuite (the material benchmark scenes); -TestSuiteOnly: only that.
    [switch] $TestSuite,
    [switch] $TestSuiteOnly
)
$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "deps.psm1") -Force
$deps = Get-PrismDeps
if (-not $Root) {
    if (-not $PSBoundParameters.ContainsKey("WorkDir")) { throw "Pass -Root (where the prefixes go) or -WorkDir." }
    $Root = Split-Path -Parent ([IO.Path]::GetFullPath($WorkDir))
}
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
Set-PrismBuildPathTrim -WorkDir $WorkDir
$Root = [IO.Path]::GetFullPath($Root)

$vkOidnPrefix = Join-Path $Root "vk_oidn-$($deps.vk_oidn.version)"
function Install-VkOidn {
    & (Join-Path $PSScriptRoot "ci\fetch_vk_oidn.ps1") -WorkDir $WorkDir -Prefix $vkOidnPrefix
    Write-Host "  vk_oidn: $vkOidnPrefix (PRISM_VK_OIDN_ROOT / vk_oidn_DIR)"
}
if ($VkOidnOnly) {
    Install-VkOidn
    return
}

$testSuitePrefix = Join-Path $Root "materialx-testsuite-$($deps.materialx_testsuite.version)"
function Install-TestSuite {
    $suite = $deps.materialx_testsuite
    $clone = Join-Path $WorkDir "materialx-testsuite-src"
    if (Test-Path -LiteralPath $clone) { Remove-Item -LiteralPath $clone -Recurse -Force }
    & git clone --depth 1 --branch $suite.tag --filter=blob:none --sparse $suite.repository $clone
    if ($LASTEXITCODE -ne 0) { throw "git clone of $($suite.repository) $($suite.tag) failed" }
    & git -C $clone sparse-checkout set --no-cone @($suite.paths)
    if ($LASTEXITCODE -ne 0) { throw "git sparse-checkout in $clone failed" }
    foreach ($path in $suite.paths) {
        $target = Join-Path $testSuitePrefix $path
        if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath (Join-Path $clone $path) -Destination $target -Recurse
    }
    Write-Host "  MaterialX TestSuite: $testSuitePrefix"
}
if ($TestSuiteOnly) {
    Install-TestSuite
    return
}

if ($DownloadTbb) {
    $tbbPrefix = Join-Path $Root "onetbb-$($deps.onetbb.version)"
    & (Join-Path $PSScriptRoot "ci\fetch_prebuilt.ps1") -Prefix $tbbPrefix -Components tbb
    $TbbRoot = Join-Path $tbbPrefix "tbb\oneapi-tbb-$($deps.onetbb.version)"
}
if (-not $TbbRoot) { throw "Pass -TbbRoot or -DownloadTbb." }
$tbbVersionHeader = Join-Path $TbbRoot "include\oneapi\tbb\version.h"
if (-not (Test-Path -LiteralPath $tbbVersionHeader)) { throw "Not a oneTBB root: $TbbRoot" }
$v = Get-Content -LiteralPath $tbbVersionHeader | Select-String "#define TBB_VERSION_(MAJOR|MINOR|PATCH) (\d+)" |
    ForEach-Object { $_.Matches[0].Groups[2].Value }
if (($v -join ".") -ne $deps.onetbb.version) {
    throw "oneTBB $($deps.onetbb.version) expected (tools/deps.json), $TbbRoot is $($v -join '.')"
}

$oidnPrefix = Join-Path $Root "oidn-$($deps.oidn.version)"
function Build-Oidn {
    & (Join-Path $PSScriptRoot "ci\build_oidn.ps1") -TbbRoot $TbbRoot -WorkDir $WorkDir -Prefix $oidnPrefix `
        -Jobs $Jobs
    Write-Host "  Open Image Denoise: $oidnPrefix (PRISM_OIDN_ROOT / OpenImageDenoise_DIR, PRISM_OIDN_RUNTIME)"
}
if ($OidnOnly) {
    Build-Oidn
    return
}

if (-not $PythonRoot) {
    $PythonRoot = Join-Path $env:LOCALAPPDATA ("Programs\Python\Python" + $deps.python.version.Replace(".", ""))
}
$pythonInfo = Get-PrismPythonInfo (Get-PrismPythonExe $PythonRoot)
# A Python other than deps.json's gets its own prefixes and work folder.
$pySuffix = $pythonInfo.Suffix
$stackWorkDir = "$($WorkDir.TrimEnd('\'))$pySuffix"

# OpenUSD's MSVC flags add /MP (one compiler per core in every project), so
# MSBuild's /m alone does not bound the load: _CL_ is appended last and wins.
if ($Jobs -gt 0) { $env:_CL_ = "/MP1" }

$ocioVersion = Get-PrismImageDepVersion opencolorio
if (-not $OcioRoot) { throw "No image libraries' prefix: pass -OcioRoot or set PRISM_IMAGE_DEPS_PREFIX" }

# The OpenUSD prefix names the OpenColorIO it was built against (hdx links it).
$prefixes = @{
    Osd  = Join-Path $Root "opensubdiv-$($deps.opensubdiv.version)$pySuffix"
    Mtlx = Join-Path $Root "materialx-$($deps.materialx.version)$pySuffix"
    Usd  = Join-Path $Root "openusd-$($deps.openusd.version)-ocio$ocioVersion$pySuffix"
}
if ($UsdOnly -and $pySuffix) {
    # OpenSubdiv and MaterialX are built without Python bindings: the default
    # prefixes serve every Python unless this one has prefixes of its own.
    foreach ($name in @("Osd", "Mtlx")) {
        if (-not (Test-Path -LiteralPath $prefixes[$name])) {
            $prefixes[$name] = $prefixes[$name].Substring(0, $prefixes[$name].Length - $pySuffix.Length)
        }
    }
}
$sw = [Diagnostics.Stopwatch]::StartNew()
$arguments = @{
    TbbRoot = $TbbRoot; OcioRoot = $OcioRoot; SourceDir = $stackWorkDir; Jobs = $Jobs; PythonRoot = $PythonRoot
    OsdPrefix = $prefixes.Osd; MaterialXPrefix = $prefixes.Mtlx; UsdPrefix = $prefixes.Usd
    SkipPipInstall = (-not $InstallPip); KeepPdb = (-not $StripPdb); UsdOnly = $UsdOnly
}
& (Join-Path $PSScriptRoot "ci\build_usd_stack.ps1") @arguments
Write-Host ("Stack built in {0:N1} min:" -f $sw.Elapsed.TotalMinutes)
$prefixes.GetEnumerator() | Sort-Object Name | ForEach-Object { Write-Host "  $($_.Value)" }
Write-Host "  oneTBB: $TbbRoot"
Write-Host "  OpenColorIO (build only): $OcioRoot"
Write-Host "  Python $($pythonInfo.Version): $PythonRoot"
if ($Oidn) { Build-Oidn }
if ($VkOidn) { Install-VkOidn }
if ($TestSuite) { Install-TestSuite }
