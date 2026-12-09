<p align="center"><img src="docs/icon.png" width="128" alt="No More Bots icon"></p>

<h1 align="center">No More Bots</h1>

<p align="center">A tiny, open-source server region selector for Dead by Daylight on Windows.<br>
Pick your servers, press Apply, and it closes itself. It uses 0 MB of RAM while you play.</p>

<p align="center"><img src="docs/picker.png" width="380" alt="Region picker"> <img src="docs/locked.png" width="380" alt="Region locked screen"></p>

## Download

Get the latest version from **[Releases](../../releases/latest)**:

- **NoMoreBots.exe** is the app.
- **NoMoreBots.bat** is the exact same app as a plain-text file you can open in Notepad and read.
  Use it if your browser blocks the exe.

## How to use

1. Run NoMoreBots.exe (or NoMoreBots.bat) and click **Yes** when Windows asks for admin rights.
2. Wait a moment for the live pings. Green is under 60 ms, yellow is under 150 ms, red is slower.
3. Click the regions you want to play on. You can pick more than one.
4. Press **Apply & close**. The app shows "Region locked" for 3 seconds and then exits completely.
5. Start or restart Dead by Daylight.

**To undo:** open the app again and press **Revert**. You go back to normal matchmaking.

## What it changes

Dead by Daylight picks a server region by pinging Amazon GameLift endpoints. No More Bots adds one
clearly marked block to your Windows hosts file (`C:\Windows\System32\drivers\etc\hosts`). That block
points the endpoints of every region you did **not** pick to `0.0.0.0`, so the game only sees the regions you chose:

```
# >>> No More Bots BEGIN (managed by No More Bots, use Revert to remove)
0.0.0.0 gamelift.us-east-1.amazonaws.com
0.0.0.0 gamelift.us-east-1.api.aws
0.0.0.0 gamelift-ping.us-east-1.api.aws
...
# <<< No More Bots END
```

It then flushes the Windows DNS cache. **Revert** removes only this block and leaves the rest of your hosts file alone.
Before its first change the app saves a backup copy as `hosts.nomorebots.bak`, next to the hosts file.

## Is it safe?

- **Open source:** all the code is in this repo. The exe is [`src/main.c`](src/main.c), about 600 lines of plain C,
  and the .bat is [`script/NoMoreBots.ps1`](script/NoMoreBots.ps1). There are no packers, no obfuscation and no installer.
- **Built in public:** every release is built by [GitHub Actions](.github/workflows/release.yml) straight from this code.
  It also gets a signed [build provenance attestation](https://docs.github.com/actions/security-for-github-actions/using-artifact-attestations),
  which proves the file came from this repo.
- **Checksums and scans:** each release lists the SHA-256 of every file, with a VirusTotal link.
- **It only touches the hosts file** (plus its one backup). It installs nothing, adds no services, does no auto-start and sends no telemetry.
- **Network:** the only traffic is the ping check to Amazon's GameLift servers.
- **It doesn't stay running:** after Apply or Revert it exits. There's no tray icon and no background process.
- **No game files are touched:** it doesn't read, inject into or modify Dead by Daylight.

### Verify a download

```powershell
Get-FileHash .\NoMoreBots.exe -Algorithm SHA256      # compare with the release notes
gh attestation verify NoMoreBots.exe --repo mercuryUwU/NoMoreBots
```

### Why Windows may still warn you

New apps that aren't code-signed show "Windows protected your PC" (SmartScreen) until enough people have
downloaded them. That isn't a virus detection. Click **More info → Run anyway**, or check the file first using the steps above.

## Build it yourself

```sh
pip install ziglang==0.17.1
sh build.sh            # writes dist/NoMoreBots.exe and dist/NoMoreBots.bat
```

## Support

If you enjoy the app, please donate on Ko-fi ☕

---

Not affiliated with Behaviour Interactive. Dead by Daylight is a trademark of its owner.
MIT License.
