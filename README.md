## *Made by a fan, for fans. Not an official Behaviour Interactive product.*
[![Steam](https://img.shields.io/badge/Steam-Profile-171a21?style=for-the-badge&logo=steam&logoColor=white)](https://steamcommunity.com/id/DestinyProtectMeFromTheWorld/)

**How it works**
1. Download **NoMoreBots.exe** and double-click it (click Yes for admin).
2. See your live ping to every region.
3. Pick your regions and press **Apply & close**.
4. Launch DBD. That's it.

**Why it's different**
- Closes completely after applying: no taskbar, no tray, 0 RAM in game
- One file, nothing to install
- **Revert** brings back normal matchmaking anytime

**Is it safe?**
It only adds a few lines to your Windows hosts file to block the regions you didn't pick, and Revert removes them. It has no background process and collects no data.

**Source code**
The full source is in [`src/`](src). Every release is built by [GitHub Actions](.github/workflows/build.yml) from this code, and its SHA256 hash is listed in the release notes. Verify your download with `certutil -hashfile NoMoreBots.exe SHA256`.
