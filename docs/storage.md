# Storage devices

Press **Start**, open **Enabled devices**, and select the devices you use. Return to the main menu and select **Save and apply options**. If editing `nhddl.cnf` by hand, use one `device=` line per device.

## Supported devices

| Device    | `nhddl.cnf`     | Requirements and notes                                      |
| --------- | --------------- | ----------------------------------------------------------- |
| ATA       | `device=ata`    | Internal HDD with an exFAT partition on an MBR or GPT disk. |
| MX4SIO    | `device=mx4sio` | SD card in an MX4SIO adapter.                               |
| USB       | `device=usb`    | Use one USB mass storage device at a time.                  |
| iLink     | `device=ilink`  | iLink (IEEE 1394) storage.                                  |
| MMCE      | `device=mmce`   | SD2PSX or MemCard PRO2.                                     |
| HD Loader | `device=hdl`    | APA-formatted internal HDD with HDL game partitions.        |
| DVR       | `device=dvr`    | PSX DESR consoles only.                                     |
| UDPFS     | `device=udpfs`  | [UDPFS server and network setup](networking.md#udpfs).      |
| SMB       | `device=smb`    | [SMB share and network setup](networking.md#smb).           |
| NFS       | `device=nfs`    | [NFS export and network setup](networking.md#nfs).          |

**Connect BDM storage devices before starting NHDDL.** Plugging one in while NHDDL is running might cause a crash or file corruption.

## Storing ISOs

On file-based devices, NHDDL looks for `.iso` and `.ISO` files in the device root and up to four directories below it. `CD/` and `DVD/` are examples of folders you can use.

```text
/
├── CD/
│   └── Ridge Racer V.iso
└── DVD/
    └── TimeSplitters.iso
```

For example, `DVD/A/B/C/Game.iso` is within scanning depth. `DVD/A/B/C/D/Game.iso` is too deep.

NHDDL skips entries starting with `.` and directories starting with `$` or `?`. It also skips the following directories.

- `nhddl`
- `neutrino`
- `APPS`
- `ART`
- `CFG`
- `CHT`
- `LNG`
- `THM`
- `VMC`
- `XEBPLUS`
- `MemoryCards`
- `bbnl`

After changing the files on your device, use **Start → Reload list** to scan again. Use **Rebuild title cache** if title IDs need to be read again.

## HD Loader

NHDDL lists games from HDL partitions on the APA-formatted HDD.  
The HDL backend does not support VMCs or virtual HDDs.

NHDDL looks for cover art and per-device and per-title settings on the OPL metadata partition. It checks `hdd0:__common/OPL/conf_hdd.cfg` first, then tries `+OPL` and `__common/OPL`.

## DVR

On PSX DESR consoles, NHDDL scans `dvr_pfs0:` (`dvr_hdd0:__xcontents`) for ISOs.

[Back to the README](../README.md)
