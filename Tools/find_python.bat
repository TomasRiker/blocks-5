REM find_python.bat - sets PY to the command that runs Python 3, or clears it
REM where there is none. CALLed by the packing scripts, and without a SETLOCAL
REM because PY is the caller's.
REM
REM The py launcher first, then python on the path, each asked with a run that
REM has nothing to do.
SET "PY="
py -3 -c "" >NUL 2>&1
IF NOT ERRORLEVEL 1 SET "PY=py -3"
IF NOT DEFINED PY python -c "" >NUL 2>&1
IF NOT DEFINED PY IF NOT ERRORLEVEL 1 SET "PY=python"
