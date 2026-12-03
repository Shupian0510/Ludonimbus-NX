# Ludonimbus for Switch

English | [简体中文](README.zh-CN.md)

Homebrew for Switch consoles running Atmosphère. It backs up your Switch saves to your own cloud through [Ludonimbus](https://github.com/Shupian0510/Ludonimbus) on your PC, and puts a save back when you choose one.

- **Every save in one place**: each Switch user's saves get their own history in your cloud, next to the same game's saves from your other Switches and your PC.
- **Take a save from anywhere**: another Switch, Ryujinx or Eden on a PC, a PC recompilation of the game, or the PC version of games with a conversion rule (such as Stardew Valley), converted for the Switch.
- **With or without the PC**: through Ludonimbus on the PC on your network, or straight to the cloud while the PC is off.
- **Feels like the Switch**: the screens look and work like the Switch's own menus, in the system's language (English and Simplified Chinese).

> Back up your saves with a tool such as JKSV before you first use it, and prefer emuMMC.

## What you need

- A Switch running Atmosphère, with the homebrew menu.
- [Ludonimbus](https://github.com/Shupian0510/Ludonimbus) 1.0 or later on a Windows or Linux PC, with a cloud connected. To pair, the Switch and the PC must be on the same network.
- To back up while the PC is off: WebDAV (Nutstore too), S3 or Google Drive as Ludonimbus's cloud. Quark, Baidu Netdisk and a folder on the PC work only through the PC.

## Install

1. Download the latest `ludonimbus.nro` from [Releases](https://github.com/Shupian0510/Ludonimbus-NX/releases/latest).
2. Copy it to `sdmc:/switch/` on the SD card.
3. Open it from the homebrew menu. Open the homebrew menu by holding R while starting a game, not from the Album: from the Album, homebrew has little memory, and games with big saves may not fit.

## Pair it with your PC

1. On the PC, in Ludonimbus: **Settings → Big screen & Switch**, turn on **Allow Switch connections**. If Windows asks whether Ludonimbus may use the network, choose **Private networks**.
2. Open Ludonimbus on the Switch. It looks for the PC on your network: pick it from the list. If it isn't listed (some routers don't pass broadcasts on), choose **Enter the PC's address…** and type the address shown on the PC under **This PC's address**.
3. Check that the certificate fingerprint on the Switch matches the one on the PC, and choose **They match**.
4. On the PC, click **Pair a new Switch** and type the 6-digit code on the Switch. The code works for 5 minutes.

Everything about this Switch is set on the PC, under **Settings → Big screen & Switch**: its name, which of its users are backed up, whether a user shares saves with users of the same name on your other Switches, whether it may reach the cloud directly, and removing it.

## Use it

There is a tab for each user whose saves are backed up, then **Settings** and **About**. Each game shows its icon and how it stands:

| Status | What it means |
|---|---|
| Backed up | The cloud has these saves |
| New saves on this Switch | Played since the last backup: back it up |
| Not backed up | The cloud has no saves of this game for this user yet |
| Newer: *Bedroom* | Another Switch (or another version of the game, such as *Steam* or *Ryujinx*) has newer progress |
| Newer save in the cloud | The cloud has a newer save of this game |
| Both changed | This Switch and the cloud both have new saves |
| Uploading… | The PC has the backup and is sending it to the cloud |
| Backed up (waiting for the PC) | In the cloud; the PC files it into the history when it runs |
| Checking… | The PC is checking the game with the cloud; the Switch asks again by itself |

| Button | |
|---|---|
| A | Open a game |
| Y | Back up all: every game with new saves |
| X | Refresh |
| B | Back |
| + | Exit |

On a game's page:

- **Back up** puts the saves on this Switch into the cloud. It never overwrites anything: if another Switch saved meanwhile, both versions are kept. If the PC is still checking the game, it waits for that first.
- **Take a save…** lists what you can take, grouped: **This Switch**, **Kept** (saves kept aside, such as the copy made before a take), **Other Switches**, **Other versions** (Ryujinx, Eden, a recompilation, the PC version, marked *(converted)* when the game's rule converts it) and **Older versions**. Pick one and choose **Overwrite**. The saves on this Switch are kept in the cloud before anything is written.
- **Undo the last take** puts back what was here before the last take, while you haven't played since.

A game you have never played with this user gets its save made when you take one, as the game would make it. Taking a save writes it in steps the game's save can hold, so even games with a small save journal (such as Breath of the Wild) take saves of any size the game allows.

## Sync through

**Settings → Sync through** chooses how this Switch syncs:

- **Automatic**: through the PC while it is on, straight to the cloud while it is off.
- **Only the PC**: always through the PC; with the PC off, nothing syncs.
- **Only the cloud, directly**: nothing goes through the PC. When it is on, the Switch only asks it whether it may still reach the cloud.

**Settings → Now** says how it syncs at the moment: through which PC, straight to which cloud, or why it can't.

## Without the PC

1. On the PC, under **Settings → Big screen & Switch**, turn on **Reach the cloud directly** for this Switch (with Google Drive, a browser opens to sign in once for this Switch alone).
2. Connect the Switch through the PC once (or choose **Connect again** in its Settings). **Direct cloud access** then shows **On**.

From then on, while the PC is off (or always, with **Only the cloud, directly**):

- **Back up** puts the saves into this Switch's inbox in the cloud, shown as *Backed up (waiting for the PC)*. While Ludonimbus runs on the PC, it files them into the history every few minutes (or when you click **Take in now**); when the Switch is back on your network, the PC takes them in at once.
- **Take a save…** offers this user's newest save, and the newest save of each other version of the game (Ryujinx, Eden, a recompilation, the PC version), which the PC readied for this Switch beforehand, converted where needed. Older versions are taken while the PC is on.

The cloud's sign-in is kept on the SD card, sealed with a key only this console has. The Google Drive sign-in is made for this Switch alone. After you turn direct access off or remove the Switch on the PC, the Switch deletes the cloud's sign-in the next time it reaches the PC; until then it stays valid. If the Switch is lost, change the WebDAV password or S3 key on the cloud's side; for Google Drive, remove Ludonimbus at [myaccount.google.com/permissions](https://myaccount.google.com/permissions), which signs out every device (Google can't revoke a single one). Ludonimbus 1.0.0 and 1.0.1 on the PC do that by themselves when you turn direct access off or remove the Switch.

## Updates

When the app opens, it asks GitHub whether there is a newer version and says so. **About → Update** downloads it, checks it against the checksum GitHub gives for the release, and opens the new version by itself. Nothing is installed until you choose it, and the old version stays until the new one is whole on the SD card. Turn the question off with **About → Check for updates when opened**; GitHub then isn't contacted unless you check yourself.

Versions before 0.4.0 can't update themselves: copy the new `ludonimbus.nro` over the old one once.

## When something goes wrong

- **No PC found**: check that Ludonimbus is open on the PC with **Allow Switch connections** on, and that both are on the same network. Then use **Enter the PC's address…**.
- **The PC doesn't know this Switch any more**: it was removed on the PC. Choose **Settings → Pair again…**.
- **Couldn't open this game's save (is the game running?)**: close the game first.
- **The save has no room for …**: the save you are taking is bigger than this game's save on the Switch can become.
- **This Switch can't reach the cloud by itself yet**: turn on **Reach the cloud directly** on the PC, then connect through the PC once.
- Something else: in Ludonimbus on the PC, **Report a problem** sends the PC's logs; say on which screen of the Switch it happened and what you did.

The app keeps its settings in `sdmc:/switch/ludonimbus/`.

## More

- [Ludonimbus](https://github.com/Shupian0510/Ludonimbus) and its [Switch page](https://shupian0510.github.io/Ludonimbus/en/platforms/switch).
- Building the app and running its tests: [docs/development.md](docs/development.md).

## Licence

[MIT](LICENSE). Uses borealis (Apache-2.0), libnx (ISC), mbedTLS (Apache-2.0), curl, jansson (MIT) and zlib; see [THIRD_PARTY.md](THIRD_PARTY.md). Not affiliated with Nintendo.
