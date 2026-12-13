#include "config/netconfig.h"
#include "config/arguments.h"
#include "config/common.h"
#include "config/config.h"
#include "dprintf.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char ipConfigFile[] = "ipconfig.cnf";
static const char smbConfigFile[] = "smb.cnf";
static const char nfsConfigFile[] = "nfs.cnf";

static NetworkConfig netConfig = {0};

const NetworkConfig *getNetworkConfig(void) { return &netConfig; }

const char *getIPAddress(void) { return netConfig.ip; }
const char *getNetMask(void) { return netConfig.mask; }
const char *getGateway(void) { return netConfig.gw; }

static void copyField(char *dst, size_t dstSize, const char *v) {
  if (!dst || dstSize == 0)
    return;
  if (v)
    strncpy(dst, v, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

void setIPAddress(const char *v) { copyField(netConfig.ip, sizeof(netConfig.ip), v); }
void setNetMask(const char *v) { copyField(netConfig.mask, sizeof(netConfig.mask), v); }
void setGateway(const char *v) { copyField(netConfig.gw, sizeof(netConfig.gw), v); }

static int loadNetworkCNF(const char *fileName, ArgumentList *out) {
  const char *root = getNHDDLRoot();
  if (!root || root[0] == '\0')
    root = getNHDDLRawRoot();
  if (!root || root[0] == '\0')
    return -ENOENT;
  char path[PATH_MAX];
  joinDevicePath(path, sizeof(path), root, fileName);
  DPRINTF("config/ipconfig: loading %s\n", path);
  memset(out, 0, sizeof(*out));
  return loadArgumentList(out, NULL, path);
}

static void applySharedArgs(ArgumentList *options) {
  for (Argument *arg = options->first; arg != NULL; arg = arg->next) {
    if (arg->isDisabled || !arg->arg)
      continue;
    if (!strcmp(arg->arg, "ip") && arg->value)
      setIPAddress(arg->value);
    else if (!strcmp(arg->arg, "mask") && arg->value)
      setNetMask(arg->value);
    else if (!strcmp(arg->arg, "gw") && arg->value)
      setGateway(arg->value);
  }
}

int loadIPConfigFile(void) {
  ArgumentList options;
  int ret = loadNetworkCNF(ipConfigFile, &options);
  if (ret) {
    if (ret == -ENOENT)
      DPRINTF("config/ipconfig: no ipconfig.cnf, will use fallbacks\n");
    return ret;
  }
  applySharedArgs(&options);
  freeArgumentListNodes(&options);
  return 0;
}

int loadSMBConfigFile(void) {
  ArgumentList options;
  int ret = loadNetworkCNF(smbConfigFile, &options);
  if (ret)
    return ret;
  for (Argument *arg = options.first; arg != NULL; arg = arg->next) {
    if (arg->isDisabled || !arg->arg || !arg->value)
      continue;
    if (!strcmp(arg->arg, "srv"))
      copyField(netConfig.smbSrv, sizeof(netConfig.smbSrv), arg->value);
    else if (!strcmp(arg->arg, "user"))
      copyField(netConfig.smbUser, sizeof(netConfig.smbUser), arg->value);
    else if (!strcmp(arg->arg, "pass"))
      copyField(netConfig.smbPass, sizeof(netConfig.smbPass), arg->value);
    else if (!strcmp(arg->arg, "share"))
      copyField(netConfig.smbShare, sizeof(netConfig.smbShare), arg->value);
  }
  freeArgumentListNodes(&options);
  return 0;
}

int loadNFSConfigFile(void) {
  ArgumentList options;
  int ret = loadNetworkCNF(nfsConfigFile, &options);
  if (ret)
    return ret;
  for (Argument *arg = options.first; arg != NULL; arg = arg->next) {
    if (arg->isDisabled || !arg->arg)
      continue;
    if (!strcmp(arg->arg, "srv") && arg->value)
      copyField(netConfig.nfsSrv, sizeof(netConfig.nfsSrv), arg->value);
    else if (!strcmp(arg->arg, "export") && arg->value)
      copyField(netConfig.nfsExport, sizeof(netConfig.nfsExport), arg->value);
    else if (!strcmp(arg->arg, "uid") && arg->value) {
      netConfig.nfsUid = atoi(arg->value);
      netConfig.nfsUidSet = 1;
    } else if (!strcmp(arg->arg, "gid") && arg->value) {
      netConfig.nfsGid = atoi(arg->value);
      netConfig.nfsGidSet = 1;
    }
  }
  freeArgumentListNodes(&options);
  return 0;
}

// Fills empty ip/mask/gw from IPCONFIG.DAT: "<IP> <MASK> <GW>"
int parseIPCONFIGDAT(void) {
  static char ipconfigPath[] = "mcX:/SYS-CONF/IPCONFIG.DAT";
  int fd = -1;
  char buf[128];
  int nread = 0;

  for (char i = '0'; i < '2'; i++) {
    ipconfigPath[2] = i;
    fd = open(ipconfigPath, O_RDONLY);
    if (fd >= 0) {
      nread = read(fd, buf, sizeof(buf) - 1);
      close(fd);
      break;
    }
  }
  if (fd < 0 || nread <= 0)
    return -ENOENT;

  buf[nread] = '\0';
  char *p = buf;
  while (isspace((unsigned char)*p))
    p++;

  char *tok[3] = {0, 0, 0};
  for (int i = 0; i < 3; i++) {
    if (*p == '\0')
      break;
    tok[i] = p;
    while (*p && !isspace((unsigned char)*p))
      p++;
    if (*p) {
      *p++ = '\0';
      while (isspace((unsigned char)*p))
        p++;
    }
  }
  if (!tok[0] || !tok[0][0])
    return -ENOENT;

  int filled = 0;
  if (tok[0] && tok[0][0] && netConfig.ip[0] == '\0') {
    setIPAddress(tok[0]);
    filled++;
  }
  if (tok[1] && tok[1][0] && netConfig.mask[0] == '\0') {
    setNetMask(tok[1]);
    filled++;
  }
  if (tok[2] && tok[2][0] && netConfig.gw[0] == '\0') {
    setGateway(tok[2]);
    filled++;
  }
  DPRINTF("config/ipconfig: got %d fields: ip=%s mask=%s gw=%s\n", filled, netConfig.ip, netConfig.mask, netConfig.gw);
  return filled;
}
