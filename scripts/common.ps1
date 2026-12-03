<#
    Helpers shared by build.ps1 and the scripts in scripts\. Dot-source this file: . "$PSScriptRoot\scripts\common.ps1"
#>

# Runs a script block that calls a native program or another script and throws $Message when the exit code is not 0.
# The text {exit} in $Message is replaced by the exit code. The block's output is passed through unchanged, so a
# caller can pipe it to Out-Host or capture it in a variable.
function Invoke-Checked {
    param([Parameter(Mandatory = $true)][scriptblock]$Script, [Parameter(Mandatory = $true)][string]$Message)
    $global:LASTEXITCODE = 0
    & $Script
    if ($LASTEXITCODE -ne 0) { throw $Message.Replace('{exit}', "$LASTEXITCODE") }
}

# Returns the path of MSBuild.exe. The VS 2026 Build Tools path comes first when it exists. Otherwise, for example on
# a CI runner or with another edition, it asks vswhere for the newest Visual Studio that has MSBuild.
function Find-MSBuild {
    $msbuild = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\MSBuild.exe'
    if (Test-Path -LiteralPath $msbuild) { return $msbuild }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $msbuild = if (Test-Path -LiteralPath $vswhere) {
        & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    }
    if (-not $msbuild) { throw 'MSBuild not found: install the Visual Studio Build Tools (C++ workload)' }
    $msbuild
}
