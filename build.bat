@echo off
setlocal DisableDelayedExpansion
"%~dp0tools\launch-python.bat" "%~dp0tools\windows.py" build %*
