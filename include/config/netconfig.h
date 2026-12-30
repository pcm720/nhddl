#ifndef _CONFIG_IPCONFIG_H_
#define _CONFIG_IPCONFIG_H_

// Shared PS2 network + per-backend overlay config (ipconfig.cnf / smb.cnf / nfs.cnf).

#define NET_IP_LEN 16
#define NET_USER_LEN 32
#define NET_PASS_LEN 32
#define NET_SHARE_LEN 64
#define NET_EXPORT_LEN 128

typedef struct {
  char ip[NET_IP_LEN];
  char mask[NET_IP_LEN];
  char gw[NET_IP_LEN];
  // SMB overlay (smb.cnf)
  char smbSrv[NET_IP_LEN];
  char smbUser[NET_USER_LEN];
  char smbPass[NET_PASS_LEN];
  char smbShare[NET_SHARE_LEN];
  // NFS overlay (nfs.cnf)
  char nfsSrv[NET_IP_LEN];
  char nfsExport[NET_EXPORT_LEN];
  int nfsUid;
  int nfsGid;
  int nfsUidSet;
  int nfsGidSet;
} NetworkConfig;

const NetworkConfig *getNetworkConfig(void);

const char *getIPAddress(void);
const char *getNetMask(void);
const char *getGateway(void);

void setIPAddress(const char *v);
void setNetMask(const char *v);
void setGateway(const char *v);

// Loads ipconfig.cnf from NHDDL root into shared fields. Missing file is OK (returns -ENOENT).
int loadIPConfigFile(void);
// Loads smb.cnf overlay. Missing file is OK.
int loadSMBConfigFile(void);
// Loads nfs.cnf overlay. Missing file is OK.
int loadNFSConfigFile(void);

// Fills any still-empty ip/mask/gw from mc?:/SYS-CONF/IPCONFIG.DAT.
// Returns number of fields filled, or negative on hard failure / nothing found.
int parseIPCONFIGDAT(void);

#endif
