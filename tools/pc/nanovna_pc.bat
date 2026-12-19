@echo off
cd /d "%~dp0"
python nanovna_pc.py
if errorlevel 1 pause
