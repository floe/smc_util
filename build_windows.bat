@echo off
setlocal EnableExtensions

rem Build both Windows 7-compatible targets from one x64-hosted VS prompt.
rem The x86 build uses InpOut32.dll; the x64 build uses InpOutx64.dll.

if not defined VSINSTALLDIR goto :missing_vs

set "VCVARS=%VSINSTALLDIR%VC\Auxiliary\Build\vcvarsall.bat"
if exist "%VCVARS%" goto :vcvars_found

set "VCVARS=%VSINSTALLDIR%VC\vcvarsall.bat"
if exist "%VCVARS%" goto :vcvars_found

goto :missing_vcvars

:missing_vs
echo Run this script from a Visual Studio x64 Native Tools Command Prompt.
exit /b 1

:missing_vcvars
echo Could not find vcvarsall.bat under:
echo "%VSINSTALLDIR%VC\"
exit /b 1

:vcvars_found
set "PROJECT_DIR=%CD%"

echo.
echo === Building native x64 executable ===
call "%VCVARS%" amd64
if errorlevel 1 exit /b %errorlevel%

cd /d "%PROJECT_DIR%"
cl /nologo /TC /W4 /O2 /MT ^
   /D_CRT_SECURE_NO_WARNINGS ^
   /D_WIN32_WINNT=0x0601 ^
   /DWINVER=0x0601 ^
   smc_util_win.c /Fe:smc_util_x64.exe ^
   /link /MACHINE:X64 /SUBSYSTEM:CONSOLE,6.01
if errorlevel 1 exit /b %errorlevel%

echo.
echo === Building x86 executable (runs on x86 and x64 Windows) ===
call "%VCVARS%" amd64_x86
if errorlevel 1 exit /b %errorlevel%

cd /d "%PROJECT_DIR%"
cl /nologo /TC /W4 /O2 /MT ^
   /D_CRT_SECURE_NO_WARNINGS ^
   /D_WIN32_WINNT=0x0601 ^
   /DWINVER=0x0601 ^
   smc_util_win.c /Fe:smc_util_x86.exe ^
   /link /MACHINE:X86 /SUBSYSTEM:CONSOLE,6.01
if errorlevel 1 exit /b %errorlevel%

rem Keep the historical executable name pointing at the native x64 build,
rem so existing tdm_on.bat / tdm_off.bat files continue to work on x64 Windows.
copy /y smc_util_x64.exe smc_util.exe >nul
if errorlevel 1 exit /b %errorlevel%

echo.
echo Built:
echo   smc_util_x64.exe  - requires InpOutx64.dll
echo   smc_util_x86.exe  - requires InpOut32.dll
echo   smc_util.exe      - compatibility copy of smc_util_x64.exe
exit /b 0
