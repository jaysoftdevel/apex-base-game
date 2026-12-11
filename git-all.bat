@echo off
setlocal DisableDelayedExpansion
call "%~dp0tools\launch-python.bat" "%~dp0tools\git_recursive.py" %*
exit /b %errorlevel%
