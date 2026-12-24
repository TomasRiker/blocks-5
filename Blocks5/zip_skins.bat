REM zip_skins.bat [/optipng]
REM
REM /optipng runs Tools\optipng over each skin's PNGs first. It is off unless
REM asked for, and the argument is handled as in zip_data.bat, which says why
REM on both counts.
REM
REM A skin whose archive already holds just what would be packed is left alone,
REM as in zip_data.bat.
SETLOCAL
SET "RUN_OPTIPNG="
IF /I "%~1"=="/optipng" SET "RUN_OPTIPNG=1"
IF NOT "%~1"=="" IF NOT DEFINED RUN_OPTIPNG ECHO   Unknown argument %1 - the only one is /optipng.
IF NOT "%~1"=="" IF NOT DEFINED RUN_OPTIPNG EXIT /B 2

CALL "%~dp0..\Tools\find_python.bat"

REM hintscroll.txt is named here rather than swept up as *.txt: password.txt
REM must stay unencrypted and is packed on its own. Another skin with this
REM marker file needs it named in its own line.
CALL :packskin blocks_01 trockeneiskaefer "*.xml *.png hintscroll.txt"
CALL :packskin blocks_02 trockeneiskaefer "*.xml *.png"
CALL :packskin blocks_03 trockeneiskaefer "*.xml *.png"
CALL :packskin blocks_04 trockeneiskaefer "*.xml *.png"
CALL :packskin space "" "*.xml *.png"
EXIT /B 0

REM %1 the skin, %2 its password or "" for none, %3 what goes in under it.
REM The tools are named through %~dp0 so that the PUSHD into the skin folder
REM does not have to be counted out in "..".
:packskin
SET "PASSWORD_ARG="
SET "PASSWORD_FILE="
IF NOT "%~2"=="" SET "PASSWORD_ARG=-p%~2"
IF NOT "%~2"=="" SET "PASSWORD_FILE=password.txt"
PUSHD "%~dp0levels\skins\%~1"
IF DEFINED RUN_OPTIPNG "%~dp0..\Tools\optipng" -o 7 *.png
IF DEFINED PY %PY% "%~dp0..\Tools\archive_current.py" "..\%~1.zip" "%~dp0zip_skins.bat" --in . %~3 %PASSWORD_FILE% && GOTO skindone
IF EXIST "..\%~1.zip" DEL "..\%~1.zip"
"%~dp0..\Tools\7za" a -tzip -mx=9 %PASSWORD_ARG% "..\%~1.zip" %~3
IF DEFINED PASSWORD_FILE "%~dp0..\Tools\7za" a -tzip -mx=9 "..\%~1.zip" %PASSWORD_FILE%
:skindone
POPD
GOTO :EOF
