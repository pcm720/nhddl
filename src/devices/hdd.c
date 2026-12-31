// APA HDD functions
#include "devices/hdd.h"
#include "config/config.h"
#include "devices/utils.h"
#include "dprintf.h"
#include <dirent.h>
#include <errno.h>
#include <hdd-ioctl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>
#include <io_common.h>

// PFS mount table
typedef struct PFSMountTableEntry {
  char *part;
  char *pfs;
} PFSMountTableEntry;

static PFSMountTableEntry pfsMountTable[4] = {
    {NULL, "pfs0:"}, //
    {NULL, "pfs1:"}, //
    {NULL, "pfs2:"}, //
    {NULL, "pfs3:"}, //
};
static char *nhddlPFSMount = NULL;
static char nhddlPFSRoot[PATH_MAX + 1];

// Mounts a partition read-write and returns its PFS mountpoint.
// Returned string must be freed by the caller.
char *mountPFSPartition(const char *path) {
  if (!path || strncmp(path, "hdd", 3))
    return NULL;

  // Get partition path
  char temp[100];
  const char *pfs = strstr(path, ":pfs:");
  size_t len = pfs ? (size_t)(pfs - path) : strlen(path);
  if (len >= sizeof(temp)) {
    DPRINTF("devices/hdd: partition path too long\n");
    return NULL;
  }
  memcpy(temp, path, len);
  temp[len] = '\0';

  PFSMountTableEntry *entry = NULL;
  for (int i = 0; i < sizeof(pfsMountTable) / sizeof(PFSMountTableEntry); i++) {
    // Check if any of mounted partitions match the target partition
    if (pfsMountTable[i].part) {
      if (!strcmp(pfsMountTable[i].part, temp))
        return strdup(pfsMountTable[i].pfs);
      continue;
    }

    // Remember the first free slot while checking the remaining mounts
    if (!entry)
      entry = &pfsMountTable[i];
  }
  if (!entry)
    return NULL;

  char *part = strdup(temp);
  char *mount = strdup(entry->pfs);
  if (!part || !mount) {
    free(part);
    free(mount);
    return NULL;
  }

  int res = fileXioMount(entry->pfs, temp, FIO_MT_RDWR);
  if (res) {
    DPRINTF("devices/hdd: failed to mount %s (%s): %d\n", temp, entry->pfs, res);
    free(part);
    free(mount);
    return NULL;
  }
  DPRINTF("devices/hdd: mounted %s to %s\n", temp, entry->pfs);
  entry->part = part;
  return mount;
}

// Unmounts partition without checking for NHDDL root
static int forceUnmountPFSPartition(const char *pfsMount) {
  for (size_t i = 0; i < sizeof(pfsMountTable) / sizeof(pfsMountTable[0]); i++) {
    PFSMountTableEntry *entry = &pfsMountTable[i];
    if (strcmp(entry->pfs, pfsMount) || !entry->part)
      continue;

    DPRINTF("devices/hdd: unmounting %s (%s)\n", entry->part, entry->pfs);
    int ret = fileXioUmount(entry->pfs);
    if (ret) {
      DPRINTF("devices/hdd: failed to unmount %s: %d\n", entry->pfs, ret);
      return ret;
    }
    free(entry->part);
    entry->part = NULL;
    break;
  }
  return 0;
}

// Resets mounts after the IOP has discarded them
void resetPFSMountTable(void) {
  for (size_t i = 0; i < sizeof(pfsMountTable) / sizeof(pfsMountTable[0]); i++) {
    free(pfsMountTable[i].part);
    pfsMountTable[i].part = NULL;
  }
  free(nhddlPFSMount);
  nhddlPFSMount = NULL;
}

// Unmounts partition
void unmountPFSPartition(const char *pfsMount) {
  if (nhddlPFSMount && !strcmp(pfsMount, nhddlPFSMount)) {
    DPRINTF("devices/hdd: not unmounting NHDDL root partition %s\n", pfsMount);
    return;
  }
  forceUnmountPFSPartition(pfsMount);
}

// Returns path to use for file I/O
const char *getNHDDLHDDRoot(void) {
  if (nhddlPFSMount)
    return nhddlPFSRoot;

  const char *root = getNHDDLRawRoot();
  if (!root)
    return root;

  nhddlPFSMount = mountPFSPartition(root);
  if (!nhddlPFSMount)
    return NULL;

  const char *relative = strstr(root, ":pfs:");
  const char *directory = relative ? relative + sizeof(":pfs:") - 1 : "";
  snprintf(nhddlPFSRoot, sizeof(nhddlPFSRoot), "%s%s", nhddlPFSMount, directory);
  return nhddlPFSRoot;
}

// Checks and returns 0 if the given device contains APA partition table.
int checkAPAHeader(const char *mountpoint) {
  int result = -1;

  uint8_t *pSectorData = (uint8_t *)malloc(512);
  if (pSectorData == NULL) {
    return -ENOMEM;
  }

  hddAtaTransfer_t *args = (hddAtaTransfer_t *)pSectorData;
  args->lba = 0;
  args->size = 1;
  result = fileXioDevctl(mountpoint, HDIOC_READSECTOR, args, sizeof(hddAtaTransfer_t), pSectorData, 512);
  if (result < 0) {
    free(pSectorData);
    return -EIO;
  }

  if (strncmp((const char *)&pSectorData[4], "APA", 3)) {
    result = 1; // Sector doesn't contain APA magic
  }

  free(pSectorData);
  return result;
}

// Unmounts NHDDL root partition. Call before IOP reboot, before booting Neutrino, and on exit.
void cleanupRootMount(void) {
  const char *root = getNHDDLRawRoot();
  if (!root || !nhddlPFSMount || strncmp(root, "hdd", 3))
    return;

  if (forceUnmountPFSPartition(nhddlPFSMount))
    return;
  free(nhddlPFSMount);
  nhddlPFSMount = NULL;
}

// Returns LBA for the given APA partition
uint32_t getHDDPartitionLBA(const char *partitionPath) {
  iox_stat_t stat = {0};
  if (fileXioGetStat(partitionPath, &stat))
    return -1;

  return stat.private_5;
}

// Converts full HDD path into PFS path
char *toPFSPath(const char *hddPath, const char *pfsMountpoint) {
  if (strncmp(hddPath, "hdd", 3) || strncmp(pfsMountpoint, "pfs", 3))
    return NULL;

  // Find :pfs: part
  const char *pfs = strstr(hddPath, ":pfs:");
  if (!pfs)
    return NULL;

  // Duplicate the original path from :pfs: and replace :pfs with pfs?
  char *path = strdup(pfs);
  if (!path)
    return NULL;

  memcpy(path, pfsMountpoint, 4);
  return path;
}
