"""Builds NoMoreBots.bat: a one-file launcher = small batch header + script/NoMoreBots.ps1.
Usage: python tools/make_bat.py script/NoMoreBots.ps1 dist/NoMoreBots.bat
"""
import sys
src,dst=sys.argv[1],sys.argv[2]
ps=open(src,newline='').read().replace('\r\n','\n')
start=ps.index('# --- Ask for admin rights')
end=ps.index('Add-Type -AssemblyName System.Windows.Forms')
ps=ps[:start]+"""# --- Admin check (the batch lines at the top already asked Windows for admin)
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) { exit }

"""+ps[end:]
head = """<# : No More Bots.bat - Dead by Daylight region selector, all in one file.
@echo off
rem ---------------------------------------------------------------------
rem  Just double-click this file. You can also open it in Notepad to read
rem  everything it does: the app itself is the PowerShell code below.
rem ---------------------------------------------------------------------
setlocal
set "RH_SELF=%~f0"
net session >nul 2>&1 || (
  powershell.exe -NoProfile -Command "Start-Process -FilePath $env:RH_SELF -Verb RunAs"
  exit /b
)
start "" powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -Command "iex ([IO.File]::ReadAllText($env:RH_SELF))"
exit /b
#>
"""
out=(head+ps).replace('\n','\r\n')
out.encode('ascii')
open(dst,'w',newline='').write(out)
