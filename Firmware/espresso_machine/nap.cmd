@echo off
setlocal
python -B "%~dp0crema.py" ota %*
exit /b %errorlevel%
