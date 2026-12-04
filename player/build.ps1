# Build uDream Screensaver (64-bit): build\uDream.scr
#   build.ps1            dev build: the render tools are this project's tools folder
#   build.ps1 -Release   for the setup: the render tools are in <Program Files>\uDream Screensaver\render
param([switch]$Release)
$ErrorActionPreference = "Continue"
$here = $PSScriptRoot
. "$here\..\tools\msvc-env.ps1" -Arch x64
$b = if ($Release) { "$here\build\release" } else { "$here\build" }
New-Item -ItemType Directory -Force $b | Out-Null

$tools = if ($Release) { "" } else { (Resolve-Path "$here\..\tools").Path -replace '\\', '\\' }
Set-Content -Encoding ascii "$b\build_info.h" "#pragma once`r`n#define UDREAM_TOOLS_DIR L`"$tools`""

fxc /nologo /T vs_5_0 /E vs_main /O3 /Fh "$b\vs.h" /Vn g_vs "$here\src\shaders.hlsl" | Out-Null
if ($LASTEXITCODE) { throw "vertex shader failed" }
fxc /nologo /T ps_5_0 /E ps_main /O3 /Fh "$b\ps.h" /Vn g_ps "$here\src\shaders.hlsl" | Out-Null
if ($LASTEXITCODE) { throw "pixel shader failed" }
rc /nologo /i "$here\src" /fo "$b\app.res" "$here\src\app.rc"
if ($LASTEXITCODE) { throw "resources failed" }

$src = Get-ChildItem "$here\src\*.cpp" | ForEach-Object { $_.FullName }
cl /nologo /utf-8 /O2 /EHsc /std:c++20 /W3 /MT /DUNICODE /D_UNICODE /I "$b" @src "$b\app.res" "/Fo$b\\" "/Fe$b\uDream.scr" `
    /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED "/MANIFESTINPUT:$here\src\app.manifest" `
    d3d11.lib dxgi.lib mfplat.lib mfreadwrite.lib mfuuid.lib windowscodecs.lib ole32.lib user32.lib gdi32.lib `
    shell32.lib avrt.lib comctl32.lib advapi32.lib
if ($LASTEXITCODE) { throw "compile failed" }
Write-Host "built: $b\uDream.scr"
