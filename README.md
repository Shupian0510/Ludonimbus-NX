# Ludonimbus for Switch

Homebrew for Switch consoles running Atmosphère: syncs your Switch saves through [Ludonimbus](https://github.com/Shupian0510/Ludonimbus) on a PC on the same network. The PC takes care of the cloud (Google Drive, WebDAV, S3, Baidu, Quark…), version history and conflicts. The same game in Ryujinx or Eden on any of your PCs uses the same saves, so you can carry on where you left off, in either direction.

> Early preview. Back up your saves before trying it, and use it on emuMMC.

## Setup

1. **On the PC**: Ludonimbus 0.7 or later → Settings → Switch → turn on **Allow Switch connections**. When Windows asks whether Ludonimbus may use the network, choose **Private networks**.
2. **On the Switch**: copy `ludonimbus.nro` to `sdmc:/switch/` and open it from the homebrew menu.
3. Choose whose saves to sync (device saves of every game are synced too).
4. Pick the PC from the list (or enter its address), check that the 16-character certificate fingerprint matches the one on the PC's Switch settings, press **Pair a new Switch** on the PC and type its 6-digit code on the Switch.

## Use

| Button | |
|---|---|
| A | Sync the selected game: upload or download, whichever is newer |
| Y | Sync all games (games changed on both sides are left for you to choose) |
| X | The game's versions in the cloud; restore one |
| R | Refresh |
| − | Pair with another PC, change user |
| + | Exit |

The list shows up at once; games the PC is still checking with the cloud say *checking...* and update by themselves. An upload is handed to the PC right away (*uploading...*): you can close Ludonimbus or turn off the Switch, the PC finishes it and retries if the cloud is away.

When both the Switch and the cloud have new saves of a game, you choose: **use the cloud's** (the Switch's saves are kept as a backup version first) or **keep the Switch's** (the cloud's stays in the version history). The PC checks this again right before saving a new version, so a list that's a few minutes old never overwrites newer saves. Nothing is overwritten without a copy in the cloud.

Opened from the Album, homebrew has little memory; for games with big saves, open the homebrew menu by holding R while starting a game.

### Not yet

- A game needs a save on the Switch before Ludonimbus can download into it: start the game once.
- Saves that need more room than the game's save size can't be written yet.
- Syncing only through a PC on the local network; directly to the cloud later.
- English only (the console font has no other scripts).

## Build

[devkitPro](https://devkitpro.org/) with `switch-dev`, `switch-mbedtls`, `switch-jansson` and `switch-zlib`:

```bash
make
```

`tests/host/` builds the shared code (network, zip, protocol, sync) for Linux and plays a Switch against a running PC: `make` there, then `./host_test <pc address> <pairing code> <work dir>`.

How the Switch and the PC talk: [docs/nx-protocol.md](https://github.com/Shupian0510/Ludonimbus/blob/main/docs/nx-protocol.md) in the main repository.

## Licence

[MIT](LICENSE). Uses libnx (ISC), mbedTLS (Apache-2.0), jansson (MIT) and zlib (zlib); see [THIRD_PARTY.md](THIRD_PARTY.md). Not affiliated with Nintendo.
