@echo off
chcp 65001 >nul
cd /d "%~dp0"
python build_store_and_release.py --base-url https://freelance-addons.net/wup
echo.
echo Dossier pret a televerser sur https://freelance-addons.net/wup/ :
echo   %cd%\dist-web\
echo.
pause
