#!/bin/sh
# Builds dist/NoMoreBots.exe (Zig cross-compiler, from any OS) and dist/NoMoreBots.bat.
#   pip install ziglang==0.17.1
#   sh build.sh
set -e
cd "$(dirname "$0")"
mkdir -p dist
ZIG="${ZIG:-python3 -m ziglang}"
(cd src && $ZIG build-exe main.c app.rc -lc -lws2_32 -luser32 -lgdi32 -lshell32 \
  -target x86_64-windows-gnu -O ReleaseFast --subsystem windows \
  -femit-bin=../dist/NoMoreBots.exe)
rm -f dist/NoMoreBots.pdb
python3 tools/make_bat.py script/NoMoreBots.ps1 dist/NoMoreBots.bat
echo "Built dist/NoMoreBots.exe and dist/NoMoreBots.bat"
