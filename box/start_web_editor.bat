@echo off
cd /d "%~dp0"
echo Starting ITG Harmonizer Web Editor on http://localhost:8765/web/ ...
start "" "http://localhost:8765/web/"
python -m http.server 8765 --directory controller
