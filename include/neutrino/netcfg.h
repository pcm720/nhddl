#ifndef _NEUTRINO_NETCFG_H_
#define _NEUTRINO_NETCFG_H_

// Rewrites network module args in Neutrino config TOMLs from NetworkConfig.
// Updates config/bsd-<bsdName>.toml for network BSDs.
// Also updates config/log-udp.toml when an IP address is configured.
// Returns 0 on success/no-op, negative errno on error.
int syncNeutrinoNetworkConfig(const char *neutrinoRoot, const char *bsdName);

#endif
