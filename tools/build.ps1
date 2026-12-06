# build.ps1 - configure and build Kun-Z (Windows, Visual Studio 2022 with C++, CMake, Ninja, Python 3.11+).
#   .\tools\build.ps1                    # windowed program -> build\windowed, copied to bin\ (studio.cmd, play.cmd)
#   .\tools\build.ps1 -Headless          # without window and sound, for tests\regress.py -> build\headless
#   .\tools\build.ps1 -Release           # the launcher and the engine without the game's code -> build\release (tools\package.py)
#   .\tools\build.ps1 -Rom D:\games\my-copy.nes -Jobs 2 -Dir D:\b
# Your own copy of the game is needed: by default original\nekketsu_soccer_j.nes (see BUILDING.md).
param([switch]$Headless, [switch]$Release, [int]$Jobs = 4, [string]$Dir = '', [string]$Rom = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$kind = if ($Headless) { 'headless' } elseif ($Release) { 'release' } else { 'windowed' }
if (-not $Dir) { $Dir = Join-Path $root "build\$kind" }
if (-not $Rom) { $Rom = Join-Path $root 'original\nekketsu_soccer_j.nes' }
if (-not (Test-Path $Rom)) { throw "No copy of the game at $Rom (BUILDING.md)" }
$Rom = (Resolve-Path $Rom).Path

# The supported copy: the SHA-1 of the file without its 16-byte header (original\rom.toml).
$want = (Select-String -Path (Join-Path $root 'original\rom.toml') -Pattern 'headerless_sha1\s*=\s*"(\w+)"').Matches[0].Groups[1].Value
$bytes = [IO.File]::ReadAllBytes($Rom)
$sha = [Security.Cryptography.SHA1]::Create().ComputeHash($bytes, 16, $bytes.Length - 16)
$got = -join ($sha | ForEach-Object { $_.ToString('X2') })
if ($got -ne $want) { throw "This is not the supported copy of the game (SHA-1 without header $got, expected $want)" }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio 2022 with the C++ tools was not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$hl = if ($Headless) { 'ON' } else { 'OFF' }
$rl = if ($Release) { 'ON' } else { 'OFF' }

cmd /c "`"$vcvars`" >nul && cmake -S `"$root\recomp`" -B `"$Dir`" -G Ninja -DCMAKE_BUILD_TYPE=Release `"-DNESRECOMP_ROM=$Rom`" -DNESRECOMP_HEADLESS=$hl -DKUNZ_RELEASE=$rl"
if ($LASTEXITCODE -ne 0) { throw 'configure failed' }
cmd /c "`"$vcvars`" >nul && cmake --build `"$Dir`" -j $Jobs"
if ($LASTEXITCODE -ne 0) { throw 'build failed' }

if (-not $Headless -and -not $Release) {
    $bin = Join-Path $root 'bin'
    New-Item -ItemType Directory -Force $bin | Out-Null
    Copy-Item "$Dir\*.dll" $bin -Force
    Copy-Item "$Dir\nes_game.exe" "$bin\NekketsuSoccer.exe" -Force
    Write-Host "Built. Play: play.cmd   Studio: studio.cmd"
} else {
    Write-Host "Built in $Dir"
}
