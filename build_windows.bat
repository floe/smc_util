@echo off
setlocal

where cl >nul 2>nul
if errorlevel 1 (
    echo Run this script from an x64 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)

cl /nologo /TC /W4 /O2 /MT ^
   /D_CRT_SECURE_NO_WARNINGS ^
   /D_WIN32_WINNT=0x0601 ^
   /DWINVER=0x0601 ^
   smc_util_win.c /Fe:smc_util.exe ^
   /link /SUBSYSTEM:CONSOLE,6.01
if errorlevel 1 exit /b %errorlevel%

echo Built smc_util.exe
