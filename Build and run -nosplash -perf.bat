@ECHO OFF
CALL "%~dp0Build.bat" /run -nosplash -perf %*
IF ERRORLEVEL 1 PAUSE
