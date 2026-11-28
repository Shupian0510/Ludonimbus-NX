# Ludonimbus for Switch

Homebrew for Switch consoles running Atmosphère: backs up your Switch saves to your own cloud through [Ludonimbus](https://github.com/Shupian0510/Ludonimbus) on a PC on the same network, and takes them back when you choose. The PC takes care of the cloud (Google Drive, WebDAV, S3, Baidu, Quark…) and the version history. Several Switches share saves per player, and you can take the save of the same game from Ryujinx or Eden on a PC (or, for games with a cross-platform rule such as Stardew Valley, from the PC version).

> Early preview. Back up your saves before trying it, and use it on emuMMC.

## Setup

1. **On the PC**: Ludonimbus 1.0 or later → Settings → Switch → turn on **Allow Switch connections**. When Windows asks whether Ludonimbus may use the network, choose **Private networks**.
2. **On the Switch**: copy `ludonimbus.nro` to `sdmc:/switch/` and open it from the homebrew menu.
3. Pick the PC from the list (or enter its address), check that the 16-character certificate fingerprint matches the one on the PC's Switch settings, press **Pair a new Switch** on the PC and type its 6-digit code on the Switch.

Everything else is set on the PC (Settings → Switch): the Switch's name, which of its users are backed up, and whether a user shares saves with users of the same name on your other Switches or keeps them apart.

## Use

| Button | |
|---|---|
| A | Back up the selected game: upload its saves. Never overwrites anything |
| X | Take a save of the game: this Switch's newest, kept ones, your other Switches', the PC's version; the current saves are kept in the cloud first |
| L | Undo the save just taken (while you haven't played since) |
| Y | Back up all games |
| R | Refresh |
| − | Pair with another PC |
| + | Exit |

Each game shows one status: *backed up*, *Switch newer* (A backs it up), *newer: Bedroom* (another Switch has newer progress: X takes it), *newer: Ryujinx* (the PC's version has newer progress), *cloud newer*, or *both changed*. When several users sync, each row says whose saves it is.

The list shows up at once; games the PC is still checking with the cloud say *checking...* and update by themselves. A backup is handed to the PC right away (*uploading...*): you can close Ludonimbus or turn off the Switch, the PC finishes it and retries if the cloud is away. Backing up never refuses: when another Switch saved meanwhile, both versions stay and each Switch sees the other's.

Nothing is written onto the Switch unless you pick a save with X and confirm, and then the saves that were there are kept in the cloud first, so L (or the version history on the PC) puts them back.

Opened from the Album, homebrew has little memory; for games with big saves, open the homebrew menu by holding R while starting a game.

### Not yet

- A game needs a save on the Switch before Ludonimbus can write into it: start the game once.
- Saves that need more room than the game's save size can't be written yet.
- Only through a PC on the local network; directly to the cloud is being designed.
- English only (the console font has no other scripts).

## Build

[devkitPro](https://devkitpro.org/) with `switch-dev`, `switch-mbedtls`, `switch-jansson` and `switch-zlib`:

```bash
make
```

`tests/host/` builds the shared code (network, zip, protocol, sync) for Linux and plays two Switches against a running PC: `make` there, then `./host_test <pc address> <pairing code> <work dir>` (with `NX_CODE_FILE` and `NX_CTL` from the PC side for the second pairing and the PC panel's settings; see `tests/host/main.cpp`).

How the Switch and the PC talk: [docs/nx-protocol.md](https://github.com/Shupian0510/Ludonimbus/blob/main/docs/nx-protocol.md) in the main repository.

## Licence

[MIT](LICENSE). Uses libnx (ISC), mbedTLS (Apache-2.0), jansson (MIT) and zlib (zlib); see [THIRD_PARTY.md](THIRD_PARTY.md). Not affiliated with Nintendo.
