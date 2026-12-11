@echo off
setlocal DisableDelayedExpansion
call "%~dp0build.bat" --target relay-release %*
exit /b %errorlevel%
