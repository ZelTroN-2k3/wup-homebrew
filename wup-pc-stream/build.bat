@echo off
setlocal
set PATH=C:\msys64\ucrt64\bin;%PATH%
cd /d "%~dp0\.."

echo [1/3] Compilation du moteur natif wup_stream_core.dll (DXGI + x264 AVX2 + WASAPI)...
gcc -O3 -Wall -shared -I wup-homebrew-2.10.1/libwupstream wup-pc-stream/core.c wup-homebrew-2.10.1/libwupstream/build/libwupstream.a -static -ld3d11 -ldxgi -lsetupapi -lws2_32 -lwinmm -lgdi32 -luser32 -lole32 -luuid -lpthread -lm -o wup-pc-stream/wup_stream_core.dll
if errorlevel 1 (
    echo Echec compilation wup_stream_core.dll.
    if /i not "%~1"=="--nopause" pause
    exit /b 1
)

echo [2/3] Publication de l'interface Pro WPF (.NET 8, fichier unique)...
dotnet publish wup-pc-stream\WupPcStream.csproj -c Release -r win-x64 --no-self-contained -p:PublishSingleFile=true -p:_RequiresILLinkPack=false -p:DebugType=None -p:DebugSymbols=false -o wup-pc-stream\publish_sf
if errorlevel 1 (
    echo Echec compilation WPF.
    if /i not "%~1"=="--nopause" pause
    exit /b 1
)

echo [3/3] Deploiement vers WUP PC Stream.exe...
copy /y "wup-pc-stream\publish_sf\WUP PC Stream.exe" "WUP PC Stream.exe" >nul
echo Compilation reussie : WUP PC Stream.exe
if /i not "%~1"=="--nopause" pause
exit /b 0
