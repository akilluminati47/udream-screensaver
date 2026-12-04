# Set up MSVC (VS 18 Build Tools) + Windows SDK for this PowerShell session without vcvarsall (slow here).
# Usage: . "tools\msvc-env.ps1" -Arch x86   (or x64)
param([ValidateSet("x86", "x64")] [string]$Arch = "x64")
$msvc = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231"
$kit = "C:\Program Files (x86)\Windows Kits\10"
$ver = "10.0.26100.0"
$env:PATH = "$msvc\bin\Hostx64\$Arch;$msvc\bin\Hostx64\x64;$kit\bin\$ver\x64;" + $env:PATH
$env:INCLUDE = "$msvc\include;$kit\Include\$ver\ucrt;$kit\Include\$ver\um;$kit\Include\$ver\shared;$kit\Include\$ver\winrt"
$env:LIB = "$msvc\lib\$Arch;$kit\Lib\$ver\ucrt\$Arch;$kit\Lib\$ver\um\$Arch"
