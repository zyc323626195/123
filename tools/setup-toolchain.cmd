@echo off
REM ===========================================================================
REM  Double-click this file to fetch the Arm toolchain + QEMU into .tools\
REM  (about 580 MB total, one time only).
REM ===========================================================================
setlocal
echo ============================================================
echo  Fetching Arm toolchain + QEMU for the E1 firmware project
echo  Target folder: %~dp0..\.tools
echo ============================================================
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0bootstrap-toolchain.ps1" %*
set RC=%ERRORLEVEL%
echo.
if %RC% NEQ 0 (
  echo [FAILED] exit code %RC% - copy the error above back to the assistant.
) else (
  echo [OK] toolchain ready. You can close this window.
)
pause
endlocal
