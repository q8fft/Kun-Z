@echo off
rem Plays the game with content\ and every pack in mods\. Options after it are passed on. Build first: tools\build.ps1.
setlocal enabledelayedexpansion
cd /d "%~dp0"
set PACKS=--content content
for /d %%d in (mods\*) do set PACKS=!PACKS! --content "%%d"
bin\NekketsuSoccer.exe original\nekketsu_soccer_j.nes %PACKS% %*
