@ECHO OFF
CALL "%~dp0Build.bat" /optipng %*
IF ERRORLEVEL 1 PAUSE
