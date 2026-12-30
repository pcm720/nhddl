# Network setup

Place the network CNF files beside `nhddl.elf`.  
Configure the server and the PS2 IP address first, then select the network device under **Start → Enabled devices** and choose **Save and apply options**.  
Restart NHDDL after editing the files so it reads the new settings.

UDPFS can be enabled alongside SMB or NFS.
SMB and NFS are mutually exclusive, so choose either SMB or NFS for a given setup.

## PS2 network settings

The example [`ipconfig.cnf`](../examples/ipconfig.cnf) uses DHCP. For a static address, set `ip`, `mask`, and `gw`.

With `ip=dhcp`, NHDDL requests an IP address from a DHCP server. Otherwise, NHDDL checks `SYS-CONF/IPCONFIG.DAT` on the memory card for any empty field.  
In LaunchELF, you can set these values under **MISC → Configure → Network Settings**.  
The file contains the IP address, subnet mask, and gateway separated by spaces (e.g. `192.168.1.111 255.255.255.0 192.168.1.1`).

If the IP address is still empty, NHDDL attempts DHCP.

## UDPFS

1. Run a UDPFS server and point it at the directory that holds your games.
2. Configure the [PS2 network settings](#ps2-network-settings).
3. Enable **UDPFS** in NHDDL (`device=udpfs`).

Available servers include:

- [udpfsd](https://github.com/pcm720/udpfsd) — supports multiple PS2 consoles and runs without Python, optimized for unattended server and router installations.
- [udpfs_server](https://github.com/rickgaiser/neutrino#udpfs--udpbd-pc-server) — the reference Python implementation distributed with Neutrino.

## SMB

1. Share the directory containing your games on the server.
2. Copy [`smb.cnf`](../examples/smb.cnf) beside `nhddl.elf` and set `srv` (server address), `share` (share name), `user`, and `pass`.
3. Configure the [PS2 network settings](#ps2-network-settings) and enable **SMB** (`device=smb`).

## NFS

1. Export the directory containing your games from the server.
2. Copy [`nfs.cnf`](../examples/nfs.cnf) beside `nhddl.elf` and set `srv` (server address) and `export` (export path). Set `uid` and `gid` if needed for access.
3. Configure the [PS2 network settings](#ps2-network-settings) and enable **NFS** (`device=nfs`).

## Write access

At game launch, NHDDL updates the matching network module settings in Neutrino's `config/bsd-*.toml` and `config/log-udp.toml`, so keep the Neutrino directory writable.  
If you store Neutrino or save title settings on an SMB share or NFS export, give the PS2 write access to the relevant directories.

[Back to the README](../README.md)
