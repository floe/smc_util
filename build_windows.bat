@echo off
setlocal

where cl >nul 2>nul
if errorlevel 1 (
    echo Run this script from an x64 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)

cl /nologo /TC /W4 /O2 /D_CRT_SECURE_NO_WARNINGS smc_util_win.c /Fe:smc_util.exe
if errorlevel 1 exit /b %errorlevel%

echo Built smc_util.exe
