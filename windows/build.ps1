<#
.SYNOPSIS
Builds windows\smoke.sln with Visual Studio 2022 and, with -Test, runs the CTest programs.
#>
[CmdletBinding()]
param(
    [ValidateRange(1, 64)][int]$Jobs = 8,
    [switch]$Test,
    [switch]$Rebuild
)
$ErrorActionPreference = 'Stop'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -latest -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -find 'MSBuild\Current\Bin\amd64\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'Visual Studio 2022 with the C++ x64 tools was not found.' }

$target = if ($Rebuild) { 'Rebuild' } else { 'Build' }
& $msbuild (Join-Path $PSScriptRoot 'smoke.sln') "/t:$target" /p:Configuration=Release /p:Platform=x64 `
    /m:1 /nr:false "/p:CL_MPCount=$Jobs" /v:minimal /nologo
if ($LASTEXITCODE -ne 0) { throw "MSBuild failed with exit code $LASTEXITCODE." }

if ($Test) {
    $failed = @()
    foreach ($name in 'media-policy', 'economy-policy', 'save-crash-policy', 'matchmaking-policy', 'udp-protocol') {
        & (Join-Path $PSScriptRoot "out\x64\Release\$name.exe")
        $code = $LASTEXITCODE
        Write-Host "$name exit code $code"
        if ($code -ne 0) { $failed += $name }
    }
    if ($failed) { throw "Failed tests: $($failed -join ', ')" }
}
