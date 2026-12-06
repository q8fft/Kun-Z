@echo off
rem Opens Kun-Z Studio. Build first: tools\build.ps1 (BUILDING.md).
cd /d "%~dp0"
start "Kun-Z Studio" /min bin\NekketsuSoccer.exe original\nekketsu_soccer_j.nes --frames 2000000000 --ram-init zeros --input studio\scene.txt --content content --view wide --sprites all --studio open
