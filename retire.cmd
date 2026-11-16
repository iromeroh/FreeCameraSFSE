@echo off
rem Remove FreeCameraSFSE from the game, keeping the INI and log in backups\ (game must be closed).
python "%~dp0tools\mod.py" retire %*
if "%~1"=="" pause
