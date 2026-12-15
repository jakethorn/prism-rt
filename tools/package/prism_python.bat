@echo off
setlocal EnableExtensions DisableDelayedExpansion
call "%~dp0env_setup.bat"
if errorlevel 1 exit /b 1

rem The package's private Python with PrismRT's Python module (import prismrt)
rem and OpenUSD's (import pxr) on its path. Arguments go to python.exe.
"%PRISM_PKG%python\python.exe" %*
exit /b %ERRORLEVEL%
