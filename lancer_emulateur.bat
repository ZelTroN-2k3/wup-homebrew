@echo off
cd /d "%~dp0wup-homebrew-2.10.1\emulator"
python sync_emu_apps.py
"..\build-vs2022\emulator\Release\wup-emu.exe" --flash "emu_flash.bin" --flash-writeback --kernel "..\kernel\build\kernel.bin" --menu "..\menu\build\apps\homebrew_menu_emu.wup" %*
