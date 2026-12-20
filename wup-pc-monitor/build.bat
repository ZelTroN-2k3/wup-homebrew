@echo off
cd /d "%~dp0"
dotnet publish WupPcMonitor.csproj -c Release -r win-x64 --no-self-contained -p:PublishSingleFile=true -o publish_sf
if errorlevel 1 exit /b 1
copy /y "publish_sf\WUP PC Monitor.exe" "..\WUP PC Monitor.exe" >nul
echo OK: ..\WUP PC Monitor.exe
