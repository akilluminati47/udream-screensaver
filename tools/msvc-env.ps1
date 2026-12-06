# Set up MSVC (VS 18 Build Tools) + Windows SDK for this PowerShell session without vcvarsall (slow here).
# Usage: . "tools\msvc-env.ps1" -Arch x86   (or x64)
# The newest MSVC and Windows SDK installed (built 1.2.6 and before with MSVC 14.51.36231, SDK 10.0.26100.0).
param([ValidateSet("x86", "x64")] [string]$Arch = "x64")
$vs = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
$where = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path "$vs\VC\Tools\MSVC") -and (Test-Path $where)) {
    $found = & $where -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($found) { $vs = $found }
}
$kit = "C:\Program Files (x86)\Windows Kits\10"
$msvc = Get-ChildItem "$vs\VC\Tools\MSVC" -Directory -ErrorAction SilentlyContinue |
    Sort-Object { [version]$_.Name } | Select-Object -Last 1
$sdk = Get-ChildItem "$kit\Include" -Directory -ErrorAction SilentlyContinue |
    Where-Object { (Test-Path "$($_.FullName)\um\windows.h") -and (Test-Path "$kit\bin\$($_.Name)\x64\rc.exe") } |
    Sort-Object { [version]$_.Name } | Select-Object -Last 1
if (-not $msvc -or -not $sdk) {
    throw "msvc-env: no MSVC or Windows SDK found (Visual Studio Build Tools with the C++ workload: VCTools)"
}
$msvc = $msvc.FullName
$ver = $sdk.Name
$env:PATH = "$msvc\bin\Hostx64\$Arch;$msvc\bin\Hostx64\x64;$kit\bin\$ver\x64;" + $env:PATH
$env:INCLUDE = "$msvc\include;$kit\Include\$ver\ucrt;$kit\Include\$ver\um;$kit\Include\$ver\shared;$kit\Include\$ver\winrt"
$env:LIB = "$msvc\lib\$Arch;$kit\Lib\$ver\ucrt\$Arch;$kit\Lib\$ver\um\$Arch"
