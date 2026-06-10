@echo off
setlocal
set "HERE=%~dp0"
set "RUNTIME=%HERE%gtk-runtime\mingw64"
cd /d "%HERE%"
set "PATH=%HERE%;%RUNTIME%\bin;C:\Windows\System32;C:\Windows"
set "HOME=%HERE%home"
set "GTK_DATA_PREFIX=%RUNTIME%"
set "GTK_EXE_PREFIX=%RUNTIME%"
set "GTK_PATH=%RUNTIME%\lib\gtk-2.0"
set "XDG_DATA_DIRS=%RUNTIME%\share"
set "FONTCONFIG_PATH=%RUNTIME%\etc\fonts"
set "FONTCONFIG_FILE=%RUNTIME%\etc\fonts\fonts.conf"
set "GDK_PIXBUF_MODULEDIR=%RUNTIME%\lib\gdk-pixbuf-2.0\2.10.0\loaders"
set "GTK_IM_MODULE_PATH=%RUNTIME%\lib\gtk-2.0\2.10.0\immodules"
"%HERE%gefans.exe" %*
echo.
echo Exit code: %ERRORLEVEL%
pause
endlocal
