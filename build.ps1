#Requires -Version 7.0
# Spacetime - Native DualSense Compatibility v1.0.1
[CmdletBinding()]
param([switch]$VerifyOnly, [string]$InstalledDll)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$project = 'Spacetime_DualSenseCompatibility'
$build = Join-Path $root 'build'
$stage = Join-Path $root 'dist\SFSE\Plugins'
$dll = Join-Path $stage "$project.dll"
$ini = Join-Path $stage "$project.ini"

function Test-SpacetimeRelease {
    param([Parameter(Mandatory)][string]$Path)
    # Read the PE without loading the plugin or starting Starfield.
    $bytes = [IO.File]::ReadAllBytes($Path)
    $pe = [BitConverter]::ToInt32($bytes, 60)
    if ([BitConverter]::ToUInt32($bytes, $pe) -ne 0x4550 -or
        [BitConverter]::ToUInt16($bytes, ($pe+4)) -ne 0x8664 -or
        ([BitConverter]::ToUInt16($bytes, ($pe+22)) -band 0x2000) -eq 0) {
        throw "Expected a Windows x64 DLL at $Path."
    }
    $ascii = [Text.Encoding]::ASCII
    $text = $ascii.GetString($bytes)
    # Data version 1, packed plugin version 0x01000010, then the plugin name.
    $header = $ascii.GetString([byte[]]@(1,0,0,0,16,0,0,1)) + $project + [char]0
    $start = $text.IndexOf($header, [StringComparison]::Ordinal)
    if ($start -lt 0 -or [BitConverter]::ToUInt32($bytes, ($start+528)) -ne 0x01100F40 -or
        -not $text.Contains('SFSEPlugin_Version') -or -not $text.Contains('SFSEPlugin_Load') -or
        -not $text.Contains('Spacetime DualSense Compatibility v1.0.1')) {
        throw 'Expected Spacetime compatibility v1.0.1 for Starfield 1.16.244.0.'
    }
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
    if ($info.FileVersion -ne '1.0.1.0' -or $info.ProductVersion -ne '1.0.1.0' -or
        $info.FileMajorPart -ne 1 -or $info.FileMinorPart -or $info.FileBuildPart -ne 1 -or $info.FilePrivatePart -or
        $info.ProductMajorPart -ne 1 -or $info.ProductMinorPart -or $info.ProductBuildPart -ne 1 -or $info.ProductPrivatePart -or
        $info.IsPreRelease -or $info.IsDebug -or $info.OriginalFilename -ne "$project.dll") {
        throw 'Expected release file and product versions 1.0.1.0 with no debug or prerelease flags.'
    }
}

function Show-SpacetimeRelease {
    Test-SpacetimeRelease -Path $dll
    if (-not (Test-Path -LiteralPath $ini -PathType Leaf)) { throw "Missing $ini." }
    $hash = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
    if ($InstalledDll) {
        if ((Get-FileHash -LiteralPath $InstalledDll -Algorithm SHA256).Hash -ne $hash) {
            throw 'The installed DLL differs from the staged release.'
        }
        Write-Host 'PASS  Installed DLL matches the staged release byte for byte.'
    }
    Write-Host 'PASS  Spacetime - Native DualSense Compatibility v1.0.1 | Windows x64 | File/Product 1.0.1.0'
    Write-Host "DLL     $dll"
    Write-Host "SHA256  $hash"
    Write-Host "INI     $ini"
}

if ($VerifyOnly) {
    Show-SpacetimeRelease
    return
}
New-Item -ItemType Directory -Path $build, $stage -Force | Out-Null

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue) -or $env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    $vswhere = Join-Path 'C:\Program Files (x86)' 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio C++ x64 Build Tools and a Windows SDK.' }
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs -or $LASTEXITCODE -ne 0) { throw 'MSVC x64 Build Tools not found.' }
    $dev = Join-Path $vs 'Common7\Tools\VsDevCmd.bat'
    Push-Location -LiteralPath (Split-Path -LiteralPath $dev)
    try {
        $lines = & $env:ComSpec /d /s /c 'call .\VsDevCmd.bat -no_logo -arch=x64 -host_arch=x64 && set'
    } finally {
        Pop-Location
    }
    if ($LASTEXITCODE -ne 0) { throw 'Could not initialize the Visual Studio x64 environment.' }
    foreach ($line in $lines) {
        if ($line -match '^([^=]+)=(.*)$') {
            [System.Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process')
        }
    }
}
foreach ($tool in 'cl.exe','rc.exe') { Get-Command $tool -ErrorAction Stop | Out-Null }
Push-Location $build
try {
    foreach ($suite in 'controller', 'menu_guard', 'indicator') {
        $exe = "$suite-tests.exe"
        & cl.exe /nologo /std:c++17 /O2 /EHsc /MT /W4 /utf-8 "$root\tests\$suite.cpp" "/Fe:$exe"
        if ($LASTEXITCODE -ne 0) { throw "Test compilation failed for $suite." }
        & (Join-Path $build $exe)
        if ($LASTEXITCODE -ne 0) { throw "Checks failed for $suite." }
    }
    & rc.exe /nologo /fo Version.res "$root\src\Version.rc"
    if ($LASTEXITCODE -ne 0) { throw 'Version resource compilation failed.' }
    & cl.exe /nologo /std:c++17 /O2 /EHsc /GR- /MT /W4 /LD /utf-8 /D_WIN32_WINNT=0x0A00 /D_CRT_SECURE_NO_WARNINGS "$root\src\Pad.cpp" "$root\src\Plugin.cpp" Version.res /link /MACHINE:X64 /INCREMENTAL:NO /OPT:REF /OPT:ICF "/OUT:$project.dll" User32.lib Hid.lib Setupapi.lib Bcrypt.lib Shell32.lib
    if ($LASTEXITCODE -ne 0) { throw 'Plugin compilation failed.' }
    $binary = Join-Path $build "$project.dll"
    Test-SpacetimeRelease -Path $binary
    Copy-Item -LiteralPath $binary -Destination $dll -Force
    Copy-Item -LiteralPath "$root\config\$project.ini" -Destination $ini -Force
    Show-SpacetimeRelease
} finally {
    Pop-Location
}
