@echo off
cd /d "%~dp0"
call LuhGeekyTune\Build.cmd
exit /b %ERRORLEVEL%
