# Everything from the disc's program to diva.dol. Nothing it makes is for sharing or committing: it
# all goes to build\wii, which git ignores. setup.ps1 finds what this needs and calls it.
#   powershell -ExecutionPolicy Bypass -File wii\build.ps1 -Elf <ULJM05472_EBOOT.BIN> -Recomp <allegrexrecomp.exe> [-Python <python.exe>] [-Check]
param([string]$Elf, [string]$Recomp, [string]$Python = "python", [switch]$Check, [int]$Jobs = 3)
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$out = "$repo\build\wii"
if ((Get-FileHash $Elf -Algorithm SHA1).Hash -ne "A6334018380F2ECD5E47D8A3F81198015FA6819C") { throw "$Elf is not ULJM05472 v1.01, decrypted" }
if (-not (Test-Path "$out\src\diva_table.c")) {
    # Unfinished work of a time before is done again.
    foreach ($d in "$out\gen", "$out\src") { if (Test-Path $d) { Remove-Item $d -Recurse -Force } }
    New-Item -ItemType Directory "$out\gen" | Out-Null
    # See psp_game_hook in src\main.c; the last five are translation.c's.
    & $Recomp emit $Elf "$out\gen" diva --hook 0886B304 --hook 08AD49B4 --hook 08864C90 --hook 0883D598 --hook 08851CD8 --hook 08815FF4 --hook 08AF1C54 --hook 08ABF1B8
    if ($LASTEXITCODE) { throw "conversion failed" }
    & $Python -I "$PSScriptRoot\tools\trim.py" $Elf "$out\gen" "$out\src"
    if ($LASTEXITCODE) { throw "trim failed" }
}
$env:PATH = "C:\devkitPro\msys2\usr\bin;$env:PATH"
if ($Check) { make -C $PSScriptRoot "-j$Jobs" CHECK=1 } else { make -C $PSScriptRoot "-j$Jobs" }
if ($LASTEXITCODE) { throw "compiling failed" }
