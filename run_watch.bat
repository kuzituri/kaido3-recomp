@echo off
rem Remote test watcher for the share folder. Start it once and leave this window open.
rem The parent writes remote\req-<id>.txt next to this file; see remote\README.txt.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0haswell_watch.ps1"
