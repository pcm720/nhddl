# Installation and updates

NHDDL launches games through Neutrino.  
Game compatibility and launch features depend on the Neutrino version you install.

## Manual installation

1. Download `nhddl-<version>.zip` from the [NHDDL Releases page](https://github.com/pcm720/nhddl/releases).
2. Extract `nhddl.elf` and copy it to a location your PS2 ELF launcher can access.

## PSU installation with wLaunchELF

1. Download `nhddl-<version>.psu` from the [NHDDL Releases page](https://github.com/pcm720/nhddl/releases) and copy it to a source drive.
2. In the wLaunchELF FileBrowser, open the source drive, highlight the PSU, and choose **Copy** from the file menu.
3. Open the destination memory card (`mc0:/` or `mc1:/`) and choose **psuPaste** from the file menu.

The installed folder includes the icon shown in the PS2 Browser.

## Installing Neutrino

Download the full [Neutrino release](https://github.com/rickgaiser/neutrino/releases).  
Create a `neutrino/` folder at the root of the device you launch NHDDL from, or at the root of an enabled game device.  
Extract the release into that folder so `neutrino.elf` is alongside `config/` and `modules/`.

Once both are installed, launch `nhddl.elf` from your ELF launcher.  
For a PSU installation, select `APP_NHDDL/nhddl.elf` on the memory card.

## Finding Neutrino

NHDDL checks these locations in order.

1. The path set in **NHDDL options → Neutrino path** or in `nhddl.cnf` with `neutrino=<path>`.
2. `neutrino.elf` in the NHDDL launch directory.
3. `neutrino/neutrino.elf` at the root of the device NHDDL was launched from.
4. `neutrino/neutrino.elf` at the root of each enabled game device. For HD Loader, NHDDL uses the [OPL metadata location](storage.md#hd-loader).

Match the case of the filenames and directories. To check which copy NHDDL found, select **Start → Neutrino version**.

## Updating NHDDL

Extract `nhddl.elf` from the new ZIP and replace the old ELF in its existing folder.  
For a PSU installation that file is `APP_NHDDL/nhddl.elf`.  
This will keep your existing settings and theme files. Neutrino is updated separately.

[Back to the README](../README.md)
