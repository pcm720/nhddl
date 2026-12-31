# Controls and configuration

## Controls

Use **Cross**/**Circle** to select or confirm and **Triangle** to go back in menus.

### Title list

- **Up**/**Down** — previous/next title. Long names scroll horizontally.
- **L1**/**R1** — previous/next page, or jump to the start/end of the list.
- **Cross**/**Circle** — launch the selected title.
- **Triangle** — title options (per-title or global Neutrino arguments).
- **Select** — view options (device filter, favorites, and sort).
- **Start** — NHDDL menu.

### Folder view

- **Cross**/**Circle** — enter a folder/device or launch the selected title.
- **Square** — title options.
- **Triangle** — go up a level.
- **Start** — NHDDL menu.

### Title options

On the main title options screen, use these controls.

- **Triangle** — save and go back.
- **Start** — discard.
- **Square** — test launch.
- **Cross**/**Circle** — toggle a setting or open its options.

In a submenu, **Triangle** returns to the main title options screen. On a path setting, **Cross**/**Circle** opens the file picker and **Square** clears the path.

## Launcher settings

Use **Start → Enabled devices** to select where NHDDL searches for titles. **NHDDL options** contains settings such as language, video mode, widescreen, folder view, probe delay, autolaunch, and the Neutrino path. **Save and apply options** applies the changes and writes `nhddl.cnf`.

Enable at least one device to display games.

### Editing CNF files

Use one option per line as `name=value` or `name`, without a leading `-`.  
Put comments on separate lines starting with `#`.  
To disable an option, put `#` in front of it. A `#` within a value is kept as part of the value.

Place [`nhddl.cnf`](../examples/nhddl.cnf) beside `nhddl.elf` if you want to edit the launcher settings by hand.  
Use one `device=` line per device.  
The `lang=` option takes a language code such as `en`.  
See [Network setup](networking.md) for network CNFs.

NHDDL gets its launch directory from the path supplied by your ELF launcher (`argv[0]`).  
It reads the launcher and network CNFs from there when that directory is accessible.

### Passing arguments

NHDDL accepts launcher options in the `-<arg>=<value>` format.  
A value such as `-video=480p` can override a setting loaded before the IOP reboot.  
Each `-device=` argument adds a device. For example, `nhddl.elf -device=udpfs` enables UDPFS.  
Use the [network config files](networking.md) for PS2 and server addresses.

- `-dvd=<image path>` — skip the UI and launch the image through Neutrino, applying global and per-title arguments.
- `-noinit` — skip IOP initialization when using `-dvd`. Load the required modules before launching NHDDL.
- `-reset` — force an IOP reboot when starting the launcher from `host:`.

## Game settings and cache files

NHDDL stores these files in `nhddl/` at the root of your game device.  
For HD Loader, this directory is on the [OPL metadata partition](storage.md#hd-loader).

| File                         | Purpose                                                                         |
| ---------------------------- | ------------------------------------------------------------------------------- |
| `nhddl/global.cnf`           | Default Neutrino arguments for games on the device.                             |
| `nhddl/title/<ISO name>.cnf` | Overrides for one title. Created when you save per-title options.               |
| `nhddl/lastTitle.bin`        | Records the last played title so NHDDL can return to it. Created automatically. |
| `nhddl/cache.bin`            | Caches title IDs to speed up scanning. Created automatically.                   |

### Global and per-title arguments

For an ISO, the config file uses the ISO filename with its final extension replaced by `.cnf`.  
For example, `DVD/SLUS_123.45.Example.iso` uses `nhddl/title/SLUS_123.45.Example.cnf`, and `CD/Example.iso` uses `nhddl/title/Example.cnf`.  

For compressed ISOs on UDPFS, the full suffix (`.chd.iso`, `.cso.iso`, `.ciso.iso`, `.zso.iso`, or `.ziso.iso`) is replaced by `.cnf`. For example, `CD/Ridge Racer V.chd.iso` uses `nhddl/title/Ridge Racer V.cnf`.

HD Loader uses the title name.

Use the same [CNF format](#editing-cnf-files) as launcher settings.

NHDDL supplies `-dvd` from the selected game and ignores `dvd` entries in these files. To launch a specific image directly, pass `-dvd=<image path>` on the NHDDL command line.

```ini
gc=03
mc0=/memcard0.bin
#mc1=/VMC/memcard1.bin
dbc
logo
```

For `mc0`, `mc1`, `ata0`, `ata0id`, and `ata1`, use paths relative to the title device (e.g. `/VMC/memcard1.bin`). NHDDL adds the device mount point when displaying and passing these paths.  
A path argument with an empty value can clear a global setting for one title. NHDDL omits that argument on launch.

The Neutrino launch limit is 16 arguments and 256 bytes total, including the ELF path, arguments NHDDL adds, and string terminators. The launch will fail if the limit is exceeded.  
Use shorter paths or remove arguments you do not need.

See the [Neutrino README](https://github.com/rickgaiser/neutrino#readme) for available Neutrino arguments.

[Back to the README](../README.md)
