#!/bin/sh
# Builds dist/NoMoreBots.exe with the Zig C compiler. Works on Windows, Linux and macOS.
#   pip install ziglang==0.17.1
#   sh build.sh
set -e
cd "$(dirname "$0")"
mkdir -p dist
ZIG="${ZIG:-python -m ziglang}"
(cd src && $ZIG build-exe main.c app.rc -lc -lws2_32 -ldnsapi -liphlpapi -lpowrprof -ladvapi32 -luser32 -lgdi32 -lshell32 -lcomdlg32 -lole32 \
  -target x86_64-windows-gnu -O ReleaseFast --subsystem windows \
  -femit-bin=../dist/NoMoreBots.exe)
rm -f dist/NoMoreBots.pdb
echo "Built dist/NoMoreBots.exe"
