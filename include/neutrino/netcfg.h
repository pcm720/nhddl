#ifndef _NEUTRINO_NETCFG_H_
#define _NEUTRINO_NETCFG_H_

// Rewrites network module args in <neutrinoRoot>/config/bsd-<bsdName>.toml from NetworkConfig.
// Returns 0 on success, negative errno on error.
// No-op if bsdName is not a network BSD
int syncNeutrinoNetworkConfig(const char *neutrinoRoot, const char *bsdName);

#endif
