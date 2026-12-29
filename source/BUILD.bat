@echo off
chcp 65001 >nul
set MAXIMO_LANG=en
title Maximo vs Army of Zin - Xbox 360
cd /d "%~dp0"
"%~dp0python\python.exe" -I "%~dp0montar.py" %*
echo.
pause
