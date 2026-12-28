# Makes the SD card's folder from a player's own ISO and decrypted executable: see the README.
# Build.bat starts it. -Iso and -Dump answer its two questions beforehand.
param([string]$Iso, [string]$Dump, [string]$Python = "python", [int]$Jobs = [Math]::Max(1, [Environment]::ProcessorCount - 1))
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$game = "$repo\Game"
$elf = "$game\PSP_GAME\SYSDIR\ULJM05472_EBOOT.BIN"
$card = "$repo\DivaWii-SD\apps\divawii"

function Stop-With($message) { Write-Host "`n$message" -ForegroundColor Yellow; exit 1 }
function Select-GameFile($title, $filter) {
    Add-Type -AssemblyName System.Windows.Forms
    $d = New-Object System.Windows.Forms.OpenFileDialog
    $d.Title = $title; $d.Filter = $filter
    if ($d.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { Stop-With "Cancelled." }
    return $d.FileName
}
# What a program says on its error stream is not a failure: its exit code tells.
function Test-Run([scriptblock]$what) { $ErrorActionPreference = "Continue"; try { & $what *> $null } catch { return $false }; return $LASTEXITCODE -eq 0 }

Write-Host "== DivaWii: making your SD card folder`n"
if (-not (Test-Run { & $Python -c "import sys; sys.exit(sys.version_info[0] != 3)" })) { Stop-With "Python 3 is needed: https://www.python.org/downloads/ - tick 'Add python.exe to PATH' when installing it." }
if (-not (Test-Run { & $Python -c "import PIL" })) { Stop-With "Python needs Pillow. Run this, then start again:`n  python -m pip install pillow" }
foreach ($f in "devkitPPC\bin\powerpc-eabi-gcc.exe", "libogc\lib\wii\libfat.a", "tools\bin\elf2dol.exe", "msys2\usr\bin\make.exe") {
    if (-not (Test-Path "C:\devkitPro\$f")) { Stop-With "devkitPro with its Wii part is needed in C:\devkitPro: https://devkitpro.org/wiki/Getting_Started`nMissing: C:\devkitPro\$f" }
}
$recomp = "$repo\allegrexrecomp.exe"
if (-not (Test-Path $recomp)) { Stop-With "allegrexrecomp.exe is missing. It is in the zip under Releases: put it next to Build.bat." }

if (-not (Test-Path "$game\PSP_GAME\SYSDIR\EBOOT.BIN")) {
    if (-not $Iso) { Write-Host "Choose the game's ISO."; $Iso = Select-GameFile "Choose the game's ISO (ULJM05472 v1.01)" "Disc image (*.iso)|*.iso" }
    Write-Host "Copying the files from the ISO..."
    & $Python "$repo\Tools\extract_iso.py" $Iso $game
    if ($LASTEXITCODE) { Remove-Item "$game\PSP_GAME" -Recurse -Force -ErrorAction SilentlyContinue; Stop-With "The ISO could not be used." }
}
if (-not (Test-Path $elf)) {
    if (-not $Dump) { Write-Host "Choose the decrypted EBOOT that PPSSPP saved."; $Dump = Select-GameFile "Choose the decrypted EBOOT saved by PPSSPP" "All files (*.*)|*.*" }
    if ((Get-FileHash $Dump -Algorithm SHA1).Hash -ne "A6334018380F2ECD5E47D8A3F81198015FA6819C") { Stop-With "This is not the decrypted EBOOT of ULJM05472 v1.01. See the README." }
    Copy-Item $Dump $elf
}

Write-Host "Compiling. This is slow, and only the first time: leave it running."
try { & "$PSScriptRoot\build.ps1" -Elf $elf -Recomp $recomp -Python $Python -Jobs $Jobs } catch { Stop-With "It did not work: $_" }

Write-Host "Drawing the English menus..."
& $Python "$PSScriptRoot\tools\english.py" $game "$repo\lang\en_images.txt" "$repo\build\wii\en_png" "$repo\build\wii\pictures.bin" | Out-File "$repo\build\wii\english.log"
if ($LASTEXITCODE) { Stop-With "The English menus could not be made: see build\wii\english.log" }

Write-Host "Putting the SD card's folder together..."
New-Item -ItemType Directory -Force "$card\english" | Out-Null
Copy-Item "$repo\sdcard\apps\divawii\*" $card -Force
Copy-Item "$repo\build\wii\fast\diva.dol" "$card\boot.dol" -Force
Copy-Item "$repo\lang\en.txt" "$card\english\words.txt" -Force
Copy-Item "$repo\build\wii\pictures.bin" "$card\english\pictures.bin" -Force
foreach ($f in "PARAM.SFO", "SYSDIR\ULJM05472_EBOOT.BIN", "USRDIR") {
    $to = "$card\game\PSP_GAME\$f"
    New-Item -ItemType Directory -Force (Split-Path -Parent $to) | Out-Null
    if (Test-Path $to) { Remove-Item $to -Recurse -Force }
    Copy-Item "$game\PSP_GAME\$f" $to -Recurse
}
Write-Host "`nDone! Copy the 'apps' folder from DivaWii-SD to your SD card." -ForegroundColor Cyan
Write-Host "Keep it to yourself: it has the game in it."
