# Run SheepHD.scr with test arguments. Starts it directly (CreateProcess): Windows' "open" for .scr adds /S and
# would start the real full-screen screensaver. Kills it if it runs past -Limit seconds.
param([Parameter(Mandatory)] [string]$Arguments, [int]$Limit = 90)
$exe = "$PSScriptRoot\..\build\SheepHD.scr"
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = (Resolve-Path $exe).Path
$psi.Arguments = $Arguments
$psi.UseShellExecute = $false
$psi.WorkingDirectory = (Get-Location).ProviderPath   # .NET's own current folder doesn't follow Set-Location
$p = [System.Diagnostics.Process]::Start($psi)
if (-not $p.WaitForExit($Limit * 1000)) {
    $p.Kill()
    Write-Host "killed after $Limit s"
    exit 1
}
Write-Host ("exit {0}, {1:N1} s" -f $p.ExitCode, ($p.ExitTime - $p.StartTime).TotalSeconds)
