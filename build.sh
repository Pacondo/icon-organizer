#!/bin/sh
# Linux:   sudo apt install g++-mingw-w64-x86-64-posix   then ./build.sh
# Windows: run ./build.sh in the MSYS2 "MinGW x64" terminal, with the mingw-w64-x86_64-gcc package installed
# Usage:   ./build.sh [output.exe] [extra compiler flags]
set -e
cd "$(dirname "$0")"
P=x86_64-w64-mingw32-
command -v ${P}windres >/dev/null 2>&1 || P=
F="-std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNTDDI_VERSION=0x0A000006"
L="-municode -mwindows -static -s -lgdiplus -lole32 -loleaut32 -luuid -lshlwapi -lshell32 -lcomctl32 -ldwmapi -lgdi32 -ladvapi32"
${P}windres app.rc -O coff -o app.res
${P}g++ $F $2 main.cpp app.res -o "${1:-IconOrganizer.exe}" $L
rm -f app.res
