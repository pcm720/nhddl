#include "neutrino/netcfg.h"
#include "config/common.h"
#include "config/netconfig.h"
#include "dprintf.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NETCFG_LINE_MAX 512
#define NETCFG_OUT_MAX (64 * 1024)
#define NETCFG_ARGS_MAX 768

enum {
  TYPE_NONE = 0,
  TYPE_MINISTACK = 1 << 0,
  TYPE_SMB = 1 << 1,
  TYPE_NFS = 1 << 2,
};

static int rewriteFlagsForBSD(const char *bsdName) {
  if (!bsdName || !bsdName[0])
    return TYPE_NONE;
  if (!strcmp(bsdName, "udpfs") || !strcmp(bsdName, "udpbd"))
    return TYPE_MINISTACK;
  if (!strcmp(bsdName, "smb"))
    return TYPE_MINISTACK | TYPE_SMB;
  if (!strcmp(bsdName, "nfs"))
    return TYPE_MINISTACK | TYPE_NFS;
  return TYPE_NONE;
}

// Returns module type for a module filename
static int getModuleType(const char *fileName, int flags) {
  if (!fileName)
    return TYPE_NONE;
  if ((flags & TYPE_MINISTACK) && !strcmp(fileName, "ministack.irx"))
    return TYPE_MINISTACK;
  if ((flags & TYPE_SMB) && (!strcmp(fileName, "smb_ioman.irx") || !strcmp(fileName, "smb_fhi.irx")))
    return TYPE_SMB;
  if ((flags & TYPE_NFS) && (!strcmp(fileName, "nfs_ioman.irx") || !strcmp(fileName, "nfs_fhi.irx")))
    return TYPE_NFS;
  return TYPE_NONE;
}

// Parses file = "name" from a TOML line into out (null-terminated). Returns 0 on match.
static int parseModuleFileName(const char *line, char *out, size_t outSize) {
  const char *p = line;
  while (*p == ' ' || *p == '\t')
    p++;
  if (strncmp(p, "file", 4) != 0)
    return -1;
  p += 4;
  while (*p == ' ' || *p == '\t')
    p++;
  if (*p != '=')
    return -1;
  p++;
  while (*p == ' ' || *p == '\t')
    p++;
  if (*p != '"')
    return -1;
  p++;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < outSize)
    out[i++] = *p++;
  if (*p != '"')
    return -1;
  out[i] = '\0';
  return 0;
}

static int isArgsLine(const char *line) {
  const char *p = line;
  while (*p == ' ' || *p == '\t')
    p++;
  return !strncmp(p, "args", 4);
}

// Appends escaped TOML string content (no surrounding quotes).
static int appendEscaped(char *dst, size_t dstSize, size_t *pos, const char *s) {
  if (!s)
    s = "";
  for (const char *p = s; *p; p++) {
    if (*pos + 2 >= dstSize)
      return -ENOMEM;
    if (*p == '\\' || *p == '"')
      dst[(*pos)++] = '\\';
    dst[(*pos)++] = *p;
  }
  return 0;
}

// Appends new argument to dst at pos
static int appendModuleArg(char *dst, size_t dstSize, size_t *pos, int *first, const char *key, const char *val) {
  if (*pos + 4 >= dstSize)
    return -ENOMEM;
  if (!*first) {
    dst[(*pos)++] = ',';
    dst[(*pos)++] = ' ';
  }
  *first = 0;
  dst[(*pos)++] = '"';
  if (appendEscaped(dst, dstSize, pos, key) || appendEscaped(dst, dstSize, pos, "=") || appendEscaped(dst, dstSize, pos, val ? val : ""))
    return -ENOMEM;
  if (*pos + 1 >= dstSize)
    return -ENOMEM;
  dst[(*pos)++] = '"';
  return 0;
}

static int buildMinistackArgs(char *out, size_t outSize) {
  size_t pos = 0;
  int first = 1;
  int n = snprintf(out, outSize, "args = [");
  if (n < 0 || (size_t)n >= outSize)
    return -ENOMEM;
  pos = (size_t)n;
  if (appendModuleArg(out, outSize, &pos, &first, "ip", getIPAddress()))
    return -ENOMEM;
  if (pos + 3 >= outSize)
    return -ENOMEM;
  out[pos++] = ']';
  out[pos++] = '\n';
  out[pos] = '\0';
  return 0;
}

static int buildSMBArgs(char *out, size_t outSize) {
  const NetworkConfig *nc = getNetworkConfig();
  size_t pos = 0;
  int first = 1;
  int n = snprintf(out, outSize, "args = [");
  if (n < 0 || (size_t)n >= outSize)
    return -ENOMEM;
  pos = (size_t)n;
  if (appendModuleArg(out, outSize, &pos, &first, "ip", nc->ip) || appendModuleArg(out, outSize, &pos, &first, "mask", nc->mask) ||
      appendModuleArg(out, outSize, &pos, &first, "gw", nc->gw) || appendModuleArg(out, outSize, &pos, &first, "srv", nc->smbSrv) ||
      appendModuleArg(out, outSize, &pos, &first, "user", nc->smbUser) || appendModuleArg(out, outSize, &pos, &first, "pass", nc->smbPass) ||
      appendModuleArg(out, outSize, &pos, &first, "share", nc->smbShare))
    return -ENOMEM;
  if (pos + 3 >= outSize)
    return -ENOMEM;
  out[pos++] = ']';
  out[pos++] = '\n';
  out[pos] = '\0';
  return 0;
}

static int buildNFSArgs(char *out, size_t outSize) {
  const NetworkConfig *nc = getNetworkConfig();
  size_t pos = 0;
  int first = 1;
  char numBuf[16];
  int n = snprintf(out, outSize, "args = [");
  if (n < 0 || (size_t)n >= outSize)
    return -ENOMEM;
  pos = (size_t)n;
  if (appendModuleArg(out, outSize, &pos, &first, "ip", nc->ip) || appendModuleArg(out, outSize, &pos, &first, "mask", nc->mask) ||
      appendModuleArg(out, outSize, &pos, &first, "gw", nc->gw) || appendModuleArg(out, outSize, &pos, &first, "srv", nc->nfsSrv) ||
      appendModuleArg(out, outSize, &pos, &first, "export", nc->nfsExport))
    return -ENOMEM;
  if (nc->nfsUidSet) {
    snprintf(numBuf, sizeof(numBuf), "%d", nc->nfsUid);
    if (appendModuleArg(out, outSize, &pos, &first, "uid", numBuf))
      return -ENOMEM;
  }
  if (nc->nfsGidSet) {
    snprintf(numBuf, sizeof(numBuf), "%d", nc->nfsGid);
    if (appendModuleArg(out, outSize, &pos, &first, "gid", numBuf))
      return -ENOMEM;
  }
  if (pos + 3 >= outSize)
    return -ENOMEM;
  out[pos++] = ']';
  out[pos++] = '\n';
  out[pos] = '\0';
  return 0;
}

static int buildArgsLine(int type, char *out, size_t outSize) {
  switch (type) {
  case TYPE_MINISTACK:
    return buildMinistackArgs(out, outSize);
  case TYPE_SMB:
    return buildSMBArgs(out, outSize);
  case TYPE_NFS:
    return buildNFSArgs(out, outSize);
  default:
    return -EINVAL;
  }
}

// Rewrites args lines in <neutrinoRoot>/<relPath> for modules matching flags.
static int syncTomlModuleArgs(const char *neutrinoRoot, const char *relPath, int flags) {
  if (!neutrinoRoot || !neutrinoRoot[0] || !relPath || !relPath[0] || flags == TYPE_NONE)
    return -EINVAL;

  char path[PATH_MAX];
  joinDevicePath(path, sizeof(path), neutrinoRoot, relPath);
  DPRINTF("neutrino/netcfg: syncing %s\n", path);

  FILE *in = fopen(path, "r");
  if (!in) {
    DPRINTF("neutrino/netcfg: cannot open %s\n", path);
    return -ENOENT;
  }

  char *outBuf = malloc(NETCFG_OUT_MAX);
  if (!outBuf) {
    fclose(in);
    return -ENOMEM;
  }
  size_t outPos = 0;
  char line[NETCFG_LINE_MAX];
  int curType = TYPE_NONE;
  int replaced = 0;
  int changed = 0;

  while (fgets(line, sizeof(line), in)) {
    char fileName[64];
    if (parseModuleFileName(line, fileName, sizeof(fileName)) == 0)
      curType = getModuleType(fileName, flags);

    if (isArgsLine(line) && curType != TYPE_NONE) {
      char argsLine[NETCFG_ARGS_MAX];
      if (buildArgsLine(curType, argsLine, sizeof(argsLine)) == 0) {
        size_t alen = strlen(argsLine);
        if (outPos + alen >= NETCFG_OUT_MAX) {
          free(outBuf);
          fclose(in);
          return -ENOMEM;
        }
        if (strcmp(line, argsLine))
          changed = 1;
        memcpy(outBuf + outPos, argsLine, alen);
        outPos += alen;
        replaced++;
        curType = TYPE_NONE; // only replace the first args under this module
        continue;
      }
    }

    size_t llen = strlen(line);
    if (outPos + llen >= NETCFG_OUT_MAX) {
      free(outBuf);
      fclose(in);
      return -ENOMEM;
    }
    memcpy(outBuf + outPos, line, llen);
    outPos += llen;
  }
  fclose(in);

  if (!replaced) {
    DPRINTF("neutrino/netcfg: no lines replaced in %s\n", path);
    free(outBuf);
    return -ENOENT;
  }

  if (!changed) {
    DPRINTF("neutrino/netcfg: %s already up to date\n", path);
    free(outBuf);
    return 0;
  }

  FILE *out = fopen(path, "w");
  if (!out) {
    DPRINTF("neutrino/netcfg: failed to open %s for writing\n", path);
    free(outBuf);
    return -EIO;
  }
  size_t written = fwrite(outBuf, 1, outPos, out);
  fclose(out);
  free(outBuf);
  if (written != outPos) {
    DPRINTF("neutrino/netcfg: short write to %s\n", path);
    return -EIO;
  }
  DPRINTF("neutrino/netcfg: updated %d lines\n", replaced);
  return 0;
}

int syncNeutrinoNetworkConfig(const char *neutrinoRoot, const char *bsdName) {
  if (!neutrinoRoot || !neutrinoRoot[0])
    return -EINVAL;

  int flags = rewriteFlagsForBSD(bsdName);
  const char *ip = getIPAddress();
  int haveIp = ip && ip[0] && strcmp(ip, "dhcp");
  if (flags == TYPE_NONE && !haveIp)
    return 0;
  if (!haveIp) {
    DPRINTF("neutrino/netcfg: IP address not valid\n");
    return -EINVAL;
  }

  int err = 0;
  if (flags != TYPE_NONE) {
    char rel[64];
    snprintf(rel, sizeof(rel), "config/bsd-%s.toml", bsdName);
    err = syncTomlModuleArgs(neutrinoRoot, rel, flags);
    if (err)
      return err;
  }

  err = syncTomlModuleArgs(neutrinoRoot, "config/log-udp.toml", TYPE_MINISTACK);
  if (err)
    return err;
  return 0;
}
