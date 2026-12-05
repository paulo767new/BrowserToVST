<#
.SYNOPSIS
    Downloads the two binary dependencies BrowserToVST needs: CEF and uBlock Lite.

.DESCRIPTION
    BrowserToVST vendors no binaries. This script fetches the exact versions the
    project is built and tested against into git-ignored folders:

        third_party\cef              CEF 150 Minimal, windows64 (~420 MB unpacked)
        third_party\ublock\uBOLite   uBlock Lite, unpacked Chromium extension

    Re-running is cheap: anything already in place is skipped.

.PARAMETER SkipCEF
    Leave CEF alone (use when you already have third_party\cef).

.PARAMETER SkipUBlockLite
    Leave the uBlock Lite extension alone.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\fetch-deps.ps1
#>

[CmdletBinding()]
param(
    [switch] $SkipCEF,
    [switch] $SkipUBlockLite
)

$ErrorActionPreference = 'Stop'

$repoRoot    = Split-Path -Parent $PSScriptRoot
$thirdParty  = Join-Path $repoRoot 'third_party'
$cefRoot     = Join-Path $thirdParty 'cef'
$extensionRoot = Join-Path $thirdParty 'ublock\uBOLite'

# Pinned versions. Keep these in sync with the README.
$cefVersion = '150.0.25+g326fdac+chromium-150.0.7871.290'
$cefUrl     = 'https://cef-builds.spotifycdn.com/cef_binary_' +
              [uri]::EscapeDataString($cefVersion) + '_windows64_minimal.tar.bz2'

$uBOVersion = '2026.1204.2038'
$uBOUrl     = "https://github.com/uBlockOrigin/uBOL-home/releases/download/$uBOVersion/" +
              "uBOLite_$uBOVersion.chromium.zip"

$tarExe = Join-Path $env:SystemRoot 'System32\tar.exe'

function Write-Step([string] $message) { Write-Host "==> $message" -ForegroundColor Cyan }
function Write-Done([string] $message) { Write-Host "    $message" -ForegroundColor DarkGray }

function Invoke-Download([string] $url, [string] $destination)
{
    if (Get-Command curl.exe -ErrorAction SilentlyContinue)
    {
        & curl.exe -fL --retry 3 --retry-delay 2 -o $destination $url
        if ($LASTEXITCODE -ne 0) { throw "curl failed ($LASTEXITCODE) downloading $url" }
        return
    }

    $savedProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'

    try
    {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri $url -OutFile $destination -UseBasicParsing
    }
    finally
    {
        $ProgressPreference = $savedProgress
    }
}

$work = Join-Path ([IO.Path]::GetTempPath()) ('browsertovst-deps-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null

try
{
    New-Item -ItemType Directory -Force -Path $thirdParty | Out-Null

    # ---------------------------------------------------------------- CEF ----
    if ($SkipCEF)
    {
        Write-Done 'CEF: skipped'
    }
    elseif (Test-Path (Join-Path $cefRoot 'cmake\FindCEF.cmake'))
    {
        Write-Done "CEF: already present in $cefRoot"
    }
    else
    {
        Write-Step "Downloading CEF $cefVersion (Minimal, windows64)"
        $archive = Join-Path $work 'cef.tar.bz2'
        Invoke-Download $cefUrl $archive

        Write-Step 'Extracting CEF'
        & $tarExe -xf $archive -C $work
        if ($LASTEXITCODE -ne 0) { throw "tar failed ($LASTEXITCODE) while extracting CEF" }

        $extracted = Get-ChildItem -Path $work -Directory -Filter 'cef_binary_*' |
                     Select-Object -First 1
        if (-not $extracted) { throw 'The CEF archive did not contain a cef_binary_* folder.' }

        if (Test-Path $cefRoot) { Remove-Item -Recurse -Force $cefRoot }
        Move-Item -Path $extracted.FullName -Destination $cefRoot

        if (-not (Test-Path (Join-Path $cefRoot 'cmake\FindCEF.cmake')))
        {
            throw "CEF extraction is incomplete: cmake\FindCEF.cmake missing from $cefRoot"
        }

        Write-Done "CEF: ready in $cefRoot"
    }

    # ------------------------------------------------------- uBlock Lite ----
    if ($SkipUBlockLite)
    {
        Write-Done 'uBlock Lite: skipped'
    }
    elseif (Test-Path (Join-Path $extensionRoot 'manifest.json'))
    {
        Write-Done "uBlock Lite: already present in $extensionRoot"
    }
    else
    {
        Write-Step "Downloading uBlock Lite $uBOVersion (Chromium)"
        $archive = Join-Path $work 'ubolite.zip'
        Invoke-Download $uBOUrl $archive

        Write-Step 'Extracting uBlock Lite'
        $extracted = Join-Path $work 'ubolite'
        Expand-Archive -Path $archive -DestinationPath $extracted -Force

        if (-not (Test-Path (Join-Path $extracted 'manifest.json')))
        {
            throw 'The uBlock Lite archive did not contain manifest.json at its root.'
        }

        $ublockDir = Split-Path -Parent $extensionRoot
        New-Item -ItemType Directory -Force -Path $ublockDir | Out-Null
        if (Test-Path $extensionRoot) { Remove-Item -Recurse -Force $extensionRoot }
        Move-Item -Path $extracted -Destination $extensionRoot

        Write-Done "uBlock Lite: ready in $extensionRoot"
    }

    Write-Host ''
    Write-Host 'Dependencies are in place. Next:' -ForegroundColor Green
    Write-Host '  cmake -B build -G "Visual Studio 17 2022" -A x64'
    Write-Host '  cmake --build build --config Release --parallel'
}
finally
{
    if (Test-Path $work) { Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue }
}
