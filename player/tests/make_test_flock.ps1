# Synthetic sheep flock for testing the player: 2560x1440, 60 fps, 320 frames per clip, encoded like the real renders.
# Each frame has a barcode along the top: 16 blocks of 160x64, bit k = block k, value = (id % 64) << 10 | frame.
# Graph: loops 101-104; edges 201 101>102, 202 102>103, 203 103>101, 204 101>103, 205 104>999 (dead end: forces a fade).
param([string]$Out = "$PSScriptRoot\flock", [int]$Frames = 320, [switch]$BFrames)
# Default: encoded like the earlier plan (no B-frames). -BFrames: like the final pipeline (B-frames, 1 slice).
$enc = if ($BFrames) { @("-preset", "veryfast", "-crf", "20", "-bf", "3") }
       else { @("-preset", "veryfast", "-crf", "20", "-tune", "fastdecode", "-x264-params", "slices=8", "-bf", "0") }
$ErrorActionPreference = "Continue"
New-Item -ItemType Directory -Force $Out | Out-Null
$clips = @(
    @(101, 101, 101), @(102, 102, 102), @(103, 103, 103), @(104, 104, 104),
    @(201, 101, 102), @(202, 102, 103), @(203, 103, 101), @(204, 101, 103), @(205, 104, 999)
)
$dur = $Frames / 60.0
foreach ($c in $clips) {
    $id, $first, $last = $c
    $name = "00248={0:D5}={1:D5}={2:D5}.avi" -f $id, $first, $last
    $dst = Join-Path $Out $name
    if (Test-Path $dst) { continue }
    $tag = $id % 64
    $hue = ($id * 47) % 360
    $bar = "if(mod(floor(($tag*1024+N)/pow(2\,floor(X/160)))\,2)\,235\,16)"
    $fc = "[0]hue=h=$hue[bg];[1]format=gray,geq=lum='$bar'[bar];[bg][bar]overlay=0:0,format=yuv420p"
    ffmpeg -v error -y -f lavfi -i "testsrc2=s=2560x1440:r=60:d=$dur" -f lavfi -i "color=c=black:s=2560x64:r=60:d=$dur" `
        -filter_complex $fc -frames:v $Frames -c:v libx264 @enc -g 120 -f avi $dst
    Write-Host ("{0} {1}" -f $name, (ffprobe -v error -select_streams v:0 -count_frames -show_entries stream=nb_read_frames -of csv=p=0 $dst))
}
