@ECHO OFF
CALL "%~dp0Build.bat" /run -nosplash -perf -novsync %*
IF ERRORLEVEL 1 PAUSE
