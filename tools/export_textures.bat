@echo off
rem Writes the game's textures as PNG files into the texture_export folder here.
rem Changed ones go in a folder named textures (see docs/GUIDE.md, "Custom textures").
cd /d "%~dp0"
start "" /b /wait "%~dp0turok_evolution.exe" --export-textures
pause
