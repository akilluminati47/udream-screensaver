@echo off
rem Render dreams on the GPU (Fractorium) into %ProgramData%\uDream\Dreams, until the goal (Render\GOAL) is reached.
rem Resumes where it stopped. uDream's settings window starts, pauses and stops it, and sets the goal.
rem Log: %ProgramData%\uDream\Render\render.log. Installed: uses the Python, Fractorium and ffmpeg beside it.
rem From the project: Python 3 (py or python on PATH), ffmpeg and Fractorium installed.
set "RENDER=%ProgramData%\uDream\Render"
if not exist "%RENDER%" mkdir "%RENDER%"
set "PY="
if exist "%~dp0python\python.exe" set PY="%~dp0python\python.exe"
if not defined PY if exist "C:\Python314\python.exe" set "PY=C:\Python314\python.exe"
if not defined PY where /q py && set "PY=py -3"
if not defined PY set "PY=python"
%PY% -I -X utf8 -u "%~dp0sheephd.py" batch >> "%RENDER%\render.log" 2>&1
