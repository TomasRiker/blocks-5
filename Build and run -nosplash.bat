@ECHO OFF
CALL "%~dp0Build.bat" /run -nosplash %*
IF ERRORLEVEL 1 PAUSE
