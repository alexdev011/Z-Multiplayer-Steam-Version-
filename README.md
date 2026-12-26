# Z Multiplayer

Multiplayer mod for the Steam PC release of **Z: The Game** (2014). Unlocks the hidden 1v1 multiplayer engine and adds co-op, LAN / Radmin VPN networking, and Steam Spacewar (AppID 480) support packed into a single executable.

## Features

- **PvP 1v1** - Red vs Blue with no AI on the 5 built-in multiplayer maps.
- **Co-op** - 2 players controlling Red together against the Blue AI across all 20 campaign levels.
- **LAN / Radmin VPN & Steam Spacewar** - direct UDP (port 27555) or Steam P2P relay with friend invites and auto-join.
- **Adaptive input delay** - replaces the hardcoded 20-tick (~1176 ms) lockstep delay with automatic ping-based tuning (down to 1 tick / ~59 ms on LAN).
- **In-game HUD** - `Multiplayer` button on the main menu, synchronized pause for both players, UTF-8 chat (English and Cyrillic), and toggleable match logs.
- **Single-file release** - `Z_Multiplayer.exe` embeds the DLL internally and stores configs/logs in `%LOCALAPPDATA%\Z_Multiplayer`.

## Usage

1. Place `Z_Multiplayer.exe` in your Z installation folder (next to `Z.exe`).
2. Run `Z_Multiplayer.exe`, select `Spacewar` or `LAN / Radmin`, and click `Play`.
3. Click `Multiplayer` in the bottom-right corner of the main menu (or press `F1`).

### Steam Spacewar
1. Make sure Steam is running on both machines.
2. Host clicks `Host`, waits for `Spacewar lobby ready`, then clicks `Invite (Steam)` or selects a friend from the `Friend` list and clicks `Invite`.
3. When the friend accepts the Steam invite, their client joins the lobby automatically.
4. Host picks the mode and map, then clicks `Start`.

### LAN / Radmin VPN
1. Host clicks `Host`.
2. Client enters the host IP address and clicks `Join`.
3. Host picks the mode and map, then clicks `Start`.

## In-Game Controls

| Key / Button | Action |
|---|---|
| `Enter` / `T` or `Chat` | Open in-game chat (bottom-left) |
| `ESC` or `Pause` | Open multiplayer menu / synchronized pause |
| `P` | Quick pause / resume for both players |
| `F1` | Open lobby window |
| `F2` or `x` on log panel | Hide / show top-left logs |

## Building from Source

Requires 32-bit MinGW (`C:\MinGW\bin` or in `PATH`):

```bat
build.bat
```

Output binary: `release\Z_Multiplayer.exe`.
