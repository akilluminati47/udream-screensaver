# Preview-mode test: a 152x112 box like the Screen Saver Settings dialog's, passed to SheepHD.scr /p <hwnd>.
# Checks the preview draws, then that closing the box ends the preview process.
param([string]$Folders, [string]$Out)
Add-Type -AssemblyName System.Windows.Forms
$exe = (Resolve-Path "$PSScriptRoot\..\build\SheepHD.scr").Path
$form = New-Object System.Windows.Forms.Form
$form.Text = "preview test"
$form.ClientSize = New-Object System.Drawing.Size(152, 112)
$form.StartPosition = "Manual"
$form.Location = New-Object System.Drawing.Point(40, 40)
$form.ShowInTaskbar = $false
$form.Show()
[System.Windows.Forms.Application]::DoEvents()
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $exe
$psi.Arguments = "/p $([int64]$form.Handle) /folders `"$Folders`" /log `"$Out\log.txt`" /report `"$Out\report.txt`" /shots `"$Out`""
$psi.UseShellExecute = $false
$p = [System.Diagnostics.Process]::Start($psi)
$t = [DateTime]::Now
while (([DateTime]::Now - $t).TotalSeconds -lt 6) { [System.Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 30 }
$alive = -not $p.HasExited
$form.Close()
$form.Dispose()
$gone = $p.WaitForExit(5000)
if (-not $gone) { $p.Kill() }
"preview ran while the box was open: $alive; exited after the box closed: $gone"
