# No More Bots

Choose which Dead by Daylight server regions you match on, on Windows.

[![Hi, it's me on Steam](https://img.shields.io/badge/Hi%2C%20it%27s%20me-Steam-171a21?style=for-the-badge&logo=steam&logoColor=white)](https://steamcommunity.com/id/DestinyProtectMeFromTheWorld/)

## How to use
1. Download **[NoMoreBot.zip](https://github.com/MercuryUwU/NoMoreBots/releases/download/v1.0.0/NoMoreBot.zip)**, unzip it and run **NoMoreBot.exe**. Click **Yes** when Windows asks for admin.
2. Check your live ping to each region.
3. Select the regions you want and press **Apply & close**.
4. Launch Dead by Daylight.

Press **Revert** at any time to go back to normal matchmaking.

## Features
- Closes completely after applying. No taskbar icon, no tray icon, no RAM used while you play.
- Single file. Nothing to install.
- **Lower my ping** (v1.1.0) selects every region at 110 ms or less from your PC. If none is that close, it selects the best one.
- **Lag spikes** (v1.1.0): each region shows its ping spikes and lost packets, and the app tells you if the lag starts in your own home network.
- **Lag fix** (v1.1.0), optional: turns off Wi-Fi power saving and limits Windows Update and Microsoft Store background downloads to 10% of your bandwidth.
- **Change icon** lets you use your own picture as the app icon.

## Is it safe?
No More Bots only adds a few lines to your Windows hosts file to block the regions you didn't select. If you turn on **Lag fix**, it also changes two Windows settings: the Wi-Fi power saving mode of your power plan and the Delivery Optimization background download limit. Windows may show "some settings are managed by your organization" while the limit is on. **Revert** removes the lines and puts both settings back as they were. It runs no background process and collects no data.

## Will it lower my ping or lag?
- **Ping:** only if you were being matched on a farther region. No More Bots chooses which region you play on. It does not change the route your internet takes to get there.
- **Lag spikes:** Lag fix helps when the spikes come from Wi-Fi power saving (mostly laptops on battery) or from Windows downloading in the background. If the app says your home network is unstable, a network cable is the best fix.
- **Bad internet route:** the app can't fix this. Route optimizers such as ExitLag send your traffic through their own servers, which can lower ping to the same region.

## Source code
The full source is in [`src/`](src). From v1.1.0 on, releases are built by [GitHub Actions](.github/workflows/build.yml) from this code. v1.0.0 was uploaded before that was set up, so it is not a build of this exact code.

The release notes list the exe's SHA256 hash. To verify your download, run this in Command Prompt and compare the result:

```
certutil -hashfile NoMoreBot.exe SHA256
```

To build it yourself: `pip install ziglang==0.17.1`, then `sh build.sh`.

---
*Made by a fan, for fans. Not an official Behaviour Interactive product.*
