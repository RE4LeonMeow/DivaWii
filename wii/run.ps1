# Runs a .dol in Dolphin for up to -Seconds, or until the log says -Until, and shows the log's end.
#   -Pictures saves every frame shown as a PNG in the profile's Dump\Frames, emptied first: slow.
#   -Slow gives the CPU 60% of its speed, for a real Wii's is lower than Dolphin says.
#   -Memory puts what is shown in the Wii's memory, as a real one does: for photos, which are purple without it.
#   -SyncSD copies the SD folder into the emulated card first: needed once, or when its files change.
param([string]$Dol, [int]$Seconds = 60, [string]$Until = "the end", [int]$Tail = 60, [switch]$SyncSD, [switch]$KeepOpen, [switch]$Pictures, [switch]$Slow, [switch]$Memory)
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$user = "$root\tools\dolphin-user"
$exe = if ($env:DOLPHIN) { $env:DOLPHIN } else { "Dolphin.exe" }   # or set DOLPHIN to where it is
$log = "$user\Logs\dolphin.log"
if (Test-Path $log) { Remove-Item $log -ErrorAction Stop }   # still there: another Dolphin uses this profile
$sync = if ($SyncSD) { "True" } else { "False" }
$frames = "$user\Dump\Frames"
if ($Pictures -and (Test-Path $frames)) { Remove-Item "$frames\*" -Recurse }
$p = Start-Process $exe -ArgumentList '-u', "`"$user`"", '-C', "Dolphin.Core.WiiSDCardEnableFolderSync=$sync", '-C', "Dolphin.Movie.DumpFrames=$Pictures", '-C', "Dolphin.Movie.DumpFramesSilent=True", '-C', "Dolphin.Core.OverclockEnable=$Slow", '-C', "Dolphin.Core.Overclock=0.6", '-C', "Graphics.Hacks.XFBToTextureEnable=$(-not $Memory)", '-b', '-e', "`"$Dol`"" -PassThru
$sw = [Diagnostics.Stopwatch]::StartNew()
while ($sw.Elapsed.TotalSeconds -lt $Seconds -and -not $p.HasExited) {
    Start-Sleep 2
    if ((Test-Path $log) -and (Select-String -Path $log -SimpleMatch $Until -Quiet)) { break }
}
"stopped after {0:N0} s, dolphin pid {1} exited={2}" -f $sw.Elapsed.TotalSeconds, $p.Id, $p.HasExited
if (Test-Path $log) { Get-Content $log | Where-Object { $_.Trim() } | Select-Object -Last $Tail }
if (-not $KeepOpen -and -not $p.HasExited) { [void]$p.CloseMainWindow(); if (-not $p.WaitForExit(8000)) { $p.Kill() } }
