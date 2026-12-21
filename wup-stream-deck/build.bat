@echo off
cd /d "%~dp0"
dotnet publish WupStreamDeck.csproj -c Release -r win-x64 --no-self-contained -p:PublishSingleFile=true -o publish_sf
if errorlevel 1 exit /b 1
copy /y "publish_sf\WUP Stream Deck Pro.exe" "..\WUP Stream Deck Pro.exe" >nul
echo OK: ..\WUP Stream Deck Pro.exe
