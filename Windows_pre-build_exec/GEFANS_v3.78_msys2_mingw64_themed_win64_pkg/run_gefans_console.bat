@echo off
set "ROOT=%~dp0"
set "PATH=%ROOT%;%PATH%"
"%ROOT%gefans.exe" %*
echo.
echo Exit code: %ERRORLEVEL%
pause
