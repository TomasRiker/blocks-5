@ECHO OFF
CALL "%~dp0Build.bat" /run %*
IF ERRORLEVEL 1 PAUSE
