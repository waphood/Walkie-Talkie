#!/bin/sh
set -eu
x86_64-w64-mingw32-clang++ WalkieTalkie.cpp -std=c++17 -DUNICODE -D_UNICODE -static -municode -mwindows -Os -s -lole32 -luuid -lgdi32 -lshell32 -ladvapi32 -o Walkie-Talkie-Setup.exe
