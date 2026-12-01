# Ludonimbus for Switch

Homebrew for Switch consoles running Atmosphère: backs up your Switch saves to your own cloud through [Ludonimbus](https://github.com/Shupian0510/Ludonimbus) on your PC, and takes them back when you choose. With the PC off, it can back up straight to the cloud too. Several Switches share saves per player, and you can take the save of the same game from Ryujinx or Eden on a PC (or, for games with a cross-platform rule such as Stardew Valley, from the PC version).

It looks and works like the Switch's own menus, in the system's language (English and Chinese for now).

> Preview. Back up your saves before trying it, and use it on emuMMC.

## Setup

1. **On the PC**: Ludonimbus 1.0 or later → Settings → Switch → turn on **Allow Switch connections**. When Windows asks whether Ludonimbus may use the network, choose **Private networks**.
2. **On the Switch**: copy `ludonimbus.nro` to `sdmc:/switch/` and open it from the homebrew menu.
3. Pick the PC from the list (or enter its address, shown on the PC under Settings → Switch, if your router doesn't pass broadcasts on), check that the 16-character certificate fingerprint matches the one in the PC's Switch settings, press **Pair a new Switch** on the PC and type its 6-digit code.

Everything else is set on the PC (Settings → Switch): the Switch's name, which of its users are backed up, whether a user shares saves with users of the same name on your other Switches, and whether the Switch may reach the cloud itself. The Switch itself only chooses how it syncs (Settings → **Sync through**): *Automatic* (the PC while it's on, the cloud directly while it's off), *Only the PC*, or *Only the cloud, directly*.

## Use

The sidebar has a tab per user whose saves are backed up, then Settings and About. Each game shows its status: *Backed up*, *New saves on this Switch*, *Newer: Bedroom* (another Switch has newer progress), *Newer: Steam* (another version of the game does), *Both changed*, *Not backed up*.

| Button | |
|---|---|
| A | Open a game |
| Y | Back up every game with new saves |
| X | Refresh |
| B | Back |
| + | Exit |

On a game's page:

- **Back up** puts its saves in the cloud. It never overwrites anything: when another Switch saved meanwhile, both versions stay. While the PC is still checking the game with the cloud, it waits for the answer first.
- **Take a save…** lists what you can take: this Switch's newest, the kept ones, your other Switches', the PC's and other versions. The saves that are on the Switch are kept in the cloud first.
- **Undo the last take** puts back what was there, while you haven't played since.

A game that has no save on this Switch yet gets one when you take a save, as the game would make it; a save too small for what is written is made bigger first.

### Without the PC

Turn on **Direct cloud access** for this Switch on the PC (Settings → Switch) and connect the Switch through the PC once. From then on, when the PC doesn't answer (or always, with **Sync through → Only the cloud, directly** on the Switch), the Switch:

- backs up straight to the cloud (into its inbox there); the PC files those backups into the history the next time it runs, and the game shows *Backed up (waiting for the PC)* until then;
- can take the newest save of each game, which the PC keeps ready for it.

Older versions, and saves of the PC's or other platforms' versions, are taken while the PC is on. Works with WebDAV (Nutstore too), S3 and Google Drive (a sign-in made for this Switch alone, which the PC can revoke). Quark, Baidu Netdisk and a folder on the PC are only reached through the PC. The sign-in is kept on the SD card, sealed with a key only this console has.

Opened from the Album, homebrew has little memory; for games with big saves, hold R while starting a game and open the homebrew menu from there.

## Build

[devkitPro](https://devkitpro.org/) with `switch-dev`, `switch-cmake`, `switch-mbedtls`, `switch-curl`, `switch-jansson`, `switch-zlib`, `switch-glfw` and `switch-mesa` (all in the `devkitpro/devkita64` Docker image), and the borealis submodule:

```bash
git submodule update --init library/borealis
cmake -B build -DPLATFORM_SWITCH=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --target ludonimbus.nro
```

`tests/host/` builds the shared code (network, zip, protocol, sync, clouds) for Linux (`make`, with `libmbedtls-dev`, `libjansson-dev`, `zlib1g-dev`):

- `./unit_test <work dir>` needs nothing else: S3 signatures against AWS's examples, the three clouds against a stand-in for HTTP, the inbox and outbox of a Switch without its PC.
- `./host_test <pc address> <pairing code> <work dir>` plays two Switches against a running PC (with `NX_CODE_FILE` and `NX_CTL` from the PC side; see `tests/host/main.cpp`).

The screens can be looked at on a Linux computer with made-up data: `cmake -B build-preview -DPLATFORM_DESKTOP=ON -DUSE_SDL2=ON -DUSE_SYSTEM_SDL2=ON`, then build `ludonimbus_preview` and run it from `build-preview` (see `source/preview/app_preview.cpp`).

How the Switch, the PC and the cloud talk: [docs/nx-protocol.md](https://github.com/Shupian0510/Ludonimbus/blob/main/docs/nx-protocol.md) in the main repository.

## Licence

[MIT](LICENSE). Uses borealis (Apache-2.0), libnx (ISC), mbedTLS (Apache-2.0), curl, jansson (MIT) and zlib; see [THIRD_PARTY.md](THIRD_PARTY.md). Not affiliated with Nintendo.
