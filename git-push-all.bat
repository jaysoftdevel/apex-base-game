@echo off
setlocal DisableDelayedExpansion
call "%~dp0tools\launch-python.bat" "%~dp0tools\git_publish.py" all %*
exit /b %errorlevel%
