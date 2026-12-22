# No More Bots

Choose which Dead by Daylight server regions you match on, on Windows.

[![Hi, it's me on Steam](https://img.shields.io/badge/Hi%2C%20it%27s%20me-Steam-171a21?style=for-the-badge&logo=steam&logoColor=white)](https://steamcommunity.com/id/DestinyProtectMeFromTheWorld/)

## How to use
1. Download **NoMoreBots.exe** from [Releases](../../releases/latest) and run it. Click **Yes** when Windows asks for admin.
2. Check your live ping to each region, or press **Select lowest ping**.
3. Select the regions you want and press **Apply & close**.
4. Launch Dead by Daylight.

Press **Revert** at any time to go back to normal matchmaking.

## Features
- Closes completely after applying. No taskbar icon, no tray icon, no RAM used while you play.
- Single file. Nothing to install.
- **Change icon** lets you use your own picture as the app icon.

## Is it safe?
No More Bots only adds a few lines to your Windows hosts file to block the regions you didn't select. **Revert** removes them. It runs no background process and collects no data.

## Will it lower my ping?
Only if you were being matched on a farther region. No More Bots chooses which region you play on. It does not change the route your internet takes to get there, so your ping to a region stays the same as without the app.

Route optimizers such as ExitLag send your traffic through their own servers, which can lower ping to the same region.

## Source code
The full source is in [`src/`](src). Every release is built by [GitHub Actions](.github/workflows/build.yml) from this code, and the release notes list the exe's SHA256 hash. To verify your download, run this in Command Prompt and compare the result:

```
certutil -hashfile NoMoreBots.exe SHA256
```

To build it yourself: `pip install ziglang==0.17.1`, then `sh build.sh`.

---
*Made by a fan, for fans. Not an official Behaviour Interactive product.*
