@ECHO OFF
CALL "%~dp0Build.bat" /rebuild /stage %*
IF ERRORLEVEL 1 PAUSE
