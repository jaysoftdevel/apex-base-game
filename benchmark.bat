@echo off
setlocal DisableDelayedExpansion
call "%~dp0tools\launch-python.bat" "%~dp0tools\drive_benchmark.py" %*
set "result=%errorlevel%"
if "%~1"=="" pause
exit /b %result%
