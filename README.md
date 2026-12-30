# NHDDL — a PS2 launcher for Neutrino

<p align="center">
  <img src="img/logo/logo.png" alt="NHDDL">
</p>

NHDDL scans supported devices for PS2 games and launches the selected title with Neutrino. It can display the Game ID for Pixel FX products and trigger per-title memory cards on SD2PSX and MemCard PRO2.

## Download

Get NHDDL from the [Releases page](https://github.com/pcm720/nhddl/releases).

- `nhddl-<version>.zip` — contains `nhddl.elf` for manual installation.
- `nhddl-<version>.psu` — optional package for users who install apps on memory cards with wLaunchELF.

See [Installation and updates](docs/installation.md) for both methods.

## Launching a game

1. Install NHDDL. Create a `neutrino/` folder at the root of the device you launch NHDDL from and extract the full [Neutrino release](https://github.com/rickgaiser/neutrino/releases) into it.
2. Put a game on a [supported device](docs/storage.md) and connect it before starting NHDDL. If your games are on a network server, follow the [network setup](docs/networking.md) first.
3. Launch NHDDL. Press **Start**, open **Enabled devices**, and select the device that holds your games.
4. Return to the main menu and select **Save and apply options**. When the list appears, select a game and press **Cross**/**Circle** to launch it.

### If you get stuck

- **The game list is empty** — check **Enabled devices**, then check where [NHDDL looks for games](docs/storage.md#storing-isos).
- **NHDDL cannot find Neutrino** — open **Start → NHDDL options → Neutrino path**, select `neutrino.elf`, then use **Save and apply options**. See [where NHDDL looks for Neutrino](docs/installation.md#finding-neutrino).

## Basic controls

- **Up**/**Down** — move through the list.
- **L1**/**R1** — page up or down.
- **Cross**/**Circle** — select, confirm, or launch the selected title.
- **Triangle** — open title options in the title list, or go back in menus and folders.
- **Square** — open title options in folder view.
- **Select** — open view options in the title list.
- **Start** — open the NHDDL menu.

See [the full controls reference](docs/configuration.md#controls) for the title editor and file picker.

## Guides

- [Installation and updates](docs/installation.md)
- [Supported devices and ISO layout](docs/storage.md)
- [Network setup for UDPFS, SMB, and NFS](docs/networking.md)
- [Controls, configuration, and per-title options](docs/configuration.md)
- [Themes and cover art](docs/appearance.md)

## UI screenshots

<details>
    <summary>Title list</summary>
    <img src="img/titles.png" alt="Title list">
</details>
<details>
    <summary>Per-title options</summary>
    <img src="img/options1.png" alt="Per-title options">
</details>
<details>
    <summary>NHDDL options</summary>
    <img src="img/options2.png" alt="NHDDL options">
</details>
