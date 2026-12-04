# Does the full-screen screensaver quit on input? Starts /s, then moves the mouse (or presses Shift).
param([string]$Folders, [ValidateSet("mouse", "key")] [string]$Kind = "mouse")
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class In {
    [StructLayout(LayoutKind.Sequential)] public struct P { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out P p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
}
"@
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = (Resolve-Path "$PSScriptRoot\..\build\SheepHD.scr").Path
$psi.Arguments = "/s /folders `"$Folders`""
$psi.UseShellExecute = $false
$p = [System.Diagnostics.Process]::Start($psi)
Start-Sleep -Milliseconds 2500
$pos = New-Object In+P
[In]::GetCursorPos([ref]$pos) | Out-Null
$t0 = [DateTime]::Now
if ($Kind -eq "mouse") {
    for ($i = 1; $i -le 6; $i++) { [In]::SetCursorPos($pos.X + 10 * $i, $pos.Y + 10 * $i) | Out-Null; Start-Sleep -Milliseconds 30 }
} else {
    [In]::keybd_event(0x10, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 40; [In]::keybd_event(0x10, 0, 2, [UIntPtr]::Zero)
}
$exited = $p.WaitForExit(3000)
$ms = ([DateTime]::Now - $t0).TotalMilliseconds
[In]::SetCursorPos($pos.X, $pos.Y) | Out-Null
if (-not $exited) { $p.Kill(); "did NOT quit on $Kind (killed)" } else { "quit on $Kind after {0:N0} ms" -f $ms }
