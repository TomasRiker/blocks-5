@ECHO OFF
REM Runs the last Release build as it is, without building or packing anything.
REM Every argument goes to the game: Run.bat -windowed
REM
REM START, so that no console window stays open behind the game, and /D because
REM the game opens data.zip relative to the working directory.
IF NOT EXIST "%~dp0Release\blocks5.exe" GOTO notbuilt
IF NOT EXIST "%~dp0Blocks5\data.zip" GOTO notbuilt
START "" /D "%~dp0Blocks5" "%~dp0Release\blocks5.exe" %*
EXIT /B

:notbuilt
ECHO Release\blocks5.exe or Blocks5\data.zip is missing. Run Build.bat first.
PAUSE
EXIT /B 1
