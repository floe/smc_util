@echo off
setlocal

"%~dp0smc_util.exe" -k MVHR -w 01 || exit /b 1
timeout /t 1 /nobreak >nul
"%~dp0smc_util.exe" -k MVMR -w 02 || exit /b 1
timeout /t 2 /nobreak >nul
