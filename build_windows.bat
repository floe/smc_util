@echo off
setlocal EnableExtensions

rem Always operate in the directory containing this script.
pushd "%~dp0"
if errorlevel 1 goto :no_project_dir
set "PROJECT_DIR=%CD%"

rem This script uses vcvarsall to switch architecture after each build.
if not defined VSINSTALLDIR goto :missing_vs

set "VCVARS=%VSINSTALLDIR%VC\Auxiliary\Build\vcvarsall.bat"
if exist "%VCVARS%" goto :vcvars_found

set "VCVARS=%VSINSTALLDIR%VC\vcvarsall.bat"
if exist "%VCVARS%" goto :vcvars_found

goto :missing_vcvars

:vcvars_found
if exist "%PROJECT_DIR%\smc_util_win.c" goto :source_found
echo Could not find smc_util_win.c in:
echo "%PROJECT_DIR%"
popd
exit /b 1

:source_found
echo.
echo === Cleaning previous build outputs ===
rem Remove both current outputs and the old _x64/compatibility outputs.
rem This prevents a failed build from leaving a stale executable behind.
del /f /q "%PROJECT_DIR%\smc_util.exe" "%PROJECT_DIR%\smc_util_x86.exe" "%PROJECT_DIR%\smc_util_x64.exe" 2>nul
rem Remove intermediates from current and previous build scripts.
del /f /q "%PROJECT_DIR%\smc_util_x86.obj" "%PROJECT_DIR%\smc_util_x64.obj" "%PROJECT_DIR%\smc_util_win.obj" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.pdb" "%PROJECT_DIR%\smc_util_x64.pdb" "%PROJECT_DIR%\smc_util.pdb" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.ilk" "%PROJECT_DIR%\smc_util_x64.ilk" "%PROJECT_DIR%\smc_util.ilk" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.exp" "%PROJECT_DIR%\smc_util_x64.exp" "%PROJECT_DIR%\smc_util.exp" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.lib" "%PROJECT_DIR%\smc_util_x64.lib" "%PROJECT_DIR%\smc_util.lib" 2>nul

echo.
echo === Building native x64 executable: smc_util.exe ===
call "%VCVARS%" amd64
if not errorlevel 1 goto :x64_environment_ready
set "BUILD_ERROR=%ERRORLEVEL%"
goto :build_failed

:x64_environment_ready
cl /nologo /TC /W4 /O2 /MT ^
   /D_CRT_SECURE_NO_WARNINGS ^
   /D_WIN32_WINNT=0x0601 ^
   /DWINVER=0x0601 ^
   /Fo"%PROJECT_DIR%\smc_util_x64.obj" ^
   "%PROJECT_DIR%\smc_util_win.c" /Fe"%PROJECT_DIR%\smc_util.exe" ^
   /link /MACHINE:X64 /SUBSYSTEM:CONSOLE,6.01
if not errorlevel 1 goto :x64_build_succeeded
set "BUILD_ERROR=%ERRORLEVEL%"
goto :build_failed

:x64_build_succeeded
echo.
echo === Building x86 executable: smc_util_x86.exe ===
call "%VCVARS%" amd64_x86
if not errorlevel 1 goto :x86_environment_ready
set "BUILD_ERROR=%ERRORLEVEL%"
goto :build_failed

:x86_environment_ready
cl /nologo /TC /W4 /O2 /MT ^
   /D_CRT_SECURE_NO_WARNINGS ^
   /D_WIN32_WINNT=0x0601 ^
   /DWINVER=0x0601 ^
   /Fo"%PROJECT_DIR%\smc_util_x86.obj" ^
   "%PROJECT_DIR%\smc_util_win.c" /Fe"%PROJECT_DIR%\smc_util_x86.exe" ^
   /link /MACHINE:X86 /SUBSYSTEM:CONSOLE,6.01
if not errorlevel 1 goto :x86_build_succeeded
set "BUILD_ERROR=%ERRORLEVEL%"
goto :build_failed

:x86_build_succeeded
rem Object files are intermediates; remove them after successful linking.
del /f /q "%PROJECT_DIR%\smc_util_x86.obj" "%PROJECT_DIR%\smc_util_x64.obj" 2>nul

echo.
echo Build completed successfully:
echo   smc_util.exe      - native x64; requires InpOutx64.dll
echo   smc_util_x86.exe  - x86; requires InpOut32.dll
popd
exit /b 0

:build_failed
if not defined BUILD_ERROR set "BUILD_ERROR=1"
echo.
echo Build failed with exit code %BUILD_ERROR%.
echo Removing partial outputs so they cannot be mistaken for a successful build.
del /f /q "%PROJECT_DIR%\smc_util.exe" "%PROJECT_DIR%\smc_util_x86.exe" "%PROJECT_DIR%\smc_util_x64.exe" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.obj" "%PROJECT_DIR%\smc_util_x64.obj" "%PROJECT_DIR%\smc_util_win.obj" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.pdb" "%PROJECT_DIR%\smc_util_x64.pdb" "%PROJECT_DIR%\smc_util.pdb" 2>nul
del /f /q "%PROJECT_DIR%\smc_util_x86.ilk" "%PROJECT_DIR%\smc_util_x64.ilk" "%PROJECT_DIR%\smc_util.ilk" 2>nul
popd
exit /b %BUILD_ERROR%

:missing_vs
echo Run this script from a Visual Studio x64 Native Tools Command Prompt.
popd
exit /b 1

:missing_vcvars
echo Could not find vcvarsall.bat under:
echo "%VSINSTALLDIR%VC\"
popd
exit /b 1

:no_project_dir
echo Could not change to the directory containing build_windows.bat.
exit /b 1
