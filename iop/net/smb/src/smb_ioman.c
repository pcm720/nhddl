/*
 * smb_ioman.irx: the "smb:" iomanX device for the loader.
 * smb:/DVD/game.iso is DVD\game.iso on the share.
 *
 * Arguments: ip= mask= gw= srv= user= pass= share=
 */
#include <errno.h>
#include <fcntl.h>
#include <iomanX.h>
#include <io_common.h>
#include <irx.h>
#include <loadcore.h>
#include <stdio.h>
#include <sysclib.h>
#include <thsemap.h>

#include "usmb2.h"
#include "ps2iop-compat.h"
#include "smb_conn.h"

IRX_ID("smb_ioman", 1, 0);

#define MAX_FILES 4
#define MAX_DIRS 4

static struct {
        uint8_t *fid;
        int64_t pos, size;
} files[MAX_FILES];

static struct {
        uint8_t *dh;
} dirs[MAX_DIRS];

static int sema;

static int smb_nop(void)
{
        return 0;
}

static int smb_eio(void)
{
        return -EIO;
}

static int ensure_conn(void)
{
        if (smb == NULL && smb_connect()) {
                return -EIO;
        }
        return 0;
}

static int fio_to_open_mode(int flags)
{
        int mode;

        if ((flags & FIO_O_RDWR) == FIO_O_RDWR) {
                mode = O_RDWR;
        } else if (flags & FIO_O_WRONLY) {
                mode = O_WRONLY;
        } else {
                mode = O_RDONLY;
        }
        if (flags & FIO_O_CREAT) {
                mode |= O_CREAT;
        }
        if (flags & FIO_O_EXCL) {
                mode |= O_EXCL;
        }
        if (flags & FIO_O_TRUNC) {
                mode |= O_TRUNC;
        }
        return mode;
}

static void fill_stat_from_netinfo(iox_stat_t *st, const uint8_t *size, uint8_t attr)
{
        memset(st, 0, sizeof(*st));
        st->mode = (attr & 0x10) ? FIO_S_IFDIR : FIO_S_IFREG;
        memcpy(&st->size, size, 4);
        memcpy(&st->hisize, size + 4, 4);
}

static int smb_dev_open(iomanX_iop_file_t *f, const char *name, int flags, int mode)
{
        int i, rc = -EMFILE;
        int omode = fio_to_open_mode(flags);
        (void)mode;

        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        for (i = 0; i < MAX_FILES; i++) {
                if (files[i].fid == NULL) {
                        break;
                }
        }
        if (i == MAX_FILES) {
                goto out;
        }
        files[i].fid = smb_open(name, omode);
        if (files[i].fid == NULL) {
                rc = (flags & FIO_O_CREAT) ? -EIO : -ENOENT;
                goto out;
        }
        if (usmb2_size(smb, files[i].fid) == -1) {
                files[i].size = 0;
        } else {
                memcpy(&files[i].size, &smb->buf[16], 8);
        }
        files[i].pos = 0;
        if (flags & FIO_O_APPEND) {
                files[i].pos = files[i].size;
        }
        f->privdata = &files[i];
        rc = 0;
out:
        SignalSema(sema);
        return rc;
}

static int smb_dev_close(iomanX_iop_file_t *f)
{
        typeof(files[0]) *file = f->privdata;

        WaitSema(sema);
        usmb2_close(smb, file->fid);
#ifdef USMB2_FEATURE_CLOSE
        free(file->fid);
#endif
        file->fid = NULL;
        SignalSema(sema);
        return 0;
}

static int smb_dev_read(iomanX_iop_file_t *f, void *buf, int size)
{
        typeof(files[0]) *file = f->privdata;
        int rc;

        if (size > file->size - file->pos) {
                size = file->size - file->pos;
        }
        if (size <= 0) {
                return 0;
        }
        WaitSema(sema);
        rc = smb_pread(file->fid, buf, size, file->pos);
        SignalSema(sema);
        if (rc < 0) {
                return -EIO;
        }
        file->pos += rc;
        return rc;
}

static int smb_dev_write(iomanX_iop_file_t *f, void *buf, int size)
{
        typeof(files[0]) *file = f->privdata;
        int rc;

        if (size <= 0) {
                return 0;
        }
        WaitSema(sema);
        rc = smb_pwrite(file->fid, buf, size, file->pos);
        SignalSema(sema);
        if (rc < 0) {
                return -EIO;
        }
        file->pos += rc;
        if (file->pos > file->size) {
                file->size = file->pos;
        }
        return rc;
}

static s64 smb_dev_lseek64(iomanX_iop_file_t *f, s64 offset, int whence)
{
        typeof(files[0]) *file = f->privdata;

        if (whence == SEEK_CUR) {
                offset += file->pos;
        } else if (whence == SEEK_END) {
                offset += file->size;
        }
        if (offset < 0) {
                return -EINVAL;
        }
        file->pos = offset;
        return offset;
}

static int smb_dev_lseek(iomanX_iop_file_t *f, int offset, int whence)
{
        return smb_dev_lseek64(f, offset, whence);
}

static int smb_dev_dopen(iomanX_iop_file_t *f, const char *name)
{
        char path[SMB_NAME_MAX + 1];
        int i, rc = -EMFILE;

        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        for (i = 0; i < MAX_DIRS; i++) {
                if (dirs[i].dh == NULL) {
                        break;
                }
        }
        if (i == MAX_DIRS) {
                goto out;
        }
        if (smb_normalize_path(name, path)) {
                rc = -ENAMETOOLONG;
                goto out;
        }
        dirs[i].dh = usmb2_opendir(smb, path);
        if (dirs[i].dh == NULL) {
                rc = -ENOENT;
                goto out;
        }
        f->privdata = &dirs[i];
        rc = 0;
out:
        SignalSema(sema);
        return rc;
}

static int smb_dev_dclose(iomanX_iop_file_t *f)
{
        typeof(dirs[0]) *dir = f->privdata;

        WaitSema(sema);
        usmb2_closedir(smb, dir->dh);
#ifdef USMB2_FEATURE_CLOSE
        free(dir->dh);
#endif
        dir->dh = NULL;
        SignalSema(sema);
        return 0;
}

static int smb_dev_dread(iomanX_iop_file_t *f, iox_dirent_t *de)
{
        typeof(dirs[0]) *dir = f->privdata;
        uint8_t *e;

        WaitSema(sema);
        e = usmb2_readdir(smb, dir->dh);
        SignalSema(sema);
        if (e == NULL) {
                return 0;
        }
        /* FileDirectoryInformation: times@0x08, size@0x28, attr@0x38, name@0x40 */
        fill_stat_from_netinfo(&de->stat, &e[0x28], e[0x38]);
        strncpy(de->name, (char *)&e[0x40], sizeof(de->name) - 1);
        de->name[sizeof(de->name) - 1] = 0;
        return 1;
}

static int smb_dev_getstat(iomanX_iop_file_t *f, const char *name, iox_stat_t *stat)
{
        char path[SMB_NAME_MAX + 1];
        uint8_t st[56];
        int rc = -ENOENT;
        (void)f;

        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (smb_normalize_path(name, path)) {
                rc = -ENAMETOOLONG;
                goto out;
        }
        if (path[0] == '\0') {
                memset(stat, 0, sizeof(*stat));
                stat->mode = FIO_S_IFDIR;
                rc = 0;
                goto out;
        }
        if (usmb2_stat(smb, path, st) == 0) {
                /* FileNetworkOpenInformation: size@0x28, attr@0x30 */
                fill_stat_from_netinfo(stat, &st[0x28], st[0x30]);
                rc = 0;
        }
out:
        SignalSema(sema);
        return rc;
}

static int smb_dev_mkdir(iomanX_iop_file_t *f, const char *name, int mode)
{
        char path[SMB_NAME_MAX + 1];
        int rc;
        (void)f;
        (void)mode;

        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (smb_normalize_path(name, path) || path[0] == '\0') {
                rc = -EINVAL;
                goto out;
        }
        rc = usmb2_mkdir(smb, path) ? -EIO : 0;
out:
        SignalSema(sema);
        return rc;
}

static int smb_dev_remove(iomanX_iop_file_t *f, const char *name)
{
        char path[SMB_NAME_MAX + 1];
        int rc;
        (void)f;

        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (smb_normalize_path(name, path) || path[0] == '\0') {
                rc = -EINVAL;
                goto out;
        }
        rc = usmb2_unlink(smb, path) ? -EIO : 0;
out:
        SignalSema(sema);
        return rc;
}

static int smb_dev_rmdir(iomanX_iop_file_t *f, const char *name)
{
        char path[SMB_NAME_MAX + 1];
        int rc;
        (void)f;

        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (smb_normalize_path(name, path) || path[0] == '\0') {
                rc = -EINVAL;
                goto out;
        }
        rc = usmb2_rmdir(smb, path) ? -EIO : 0;
out:
        SignalSema(sema);
        return rc;
}

static iomanX_iop_device_ops_t smb_ops = {
        (void *)smb_nop, /* init */
        (void *)smb_nop, /* deinit */
        (void *)smb_eio, /* format */
        smb_dev_open,
        smb_dev_close,
        smb_dev_read,
        smb_dev_write,
        smb_dev_lseek,
        (void *)smb_eio, /* ioctl */
        smb_dev_remove,
        smb_dev_mkdir,
        smb_dev_rmdir,
        smb_dev_dopen,
        smb_dev_dclose,
        smb_dev_dread,
        smb_dev_getstat,
        (void *)smb_eio, /* chstat */
        (void *)smb_eio, /* rename */
        (void *)smb_eio, /* chdir */
        (void *)smb_eio, /* sync */
        (void *)smb_eio, /* mount */
        (void *)smb_eio, /* umount */
        smb_dev_lseek64,
        (void *)smb_eio, /* devctl */
        (void *)smb_eio, /* symlink */
        (void *)smb_eio, /* readlink */
        (void *)smb_eio, /* ioctl2 */
};

static iomanX_iop_device_t smb_dev = {
        "smb", IOP_DT_FSEXT | IOP_DT_FS, 1, "smb", &smb_ops
};

int _start(int argc, char *argv[])
{
        iop_sema_t s = { 0, 0, 1, 1 };

        smb_args(argc, argv);
        if (smb_connect()) {
                return MODULE_NO_RESIDENT_END;
        }
        sema = CreateSema(&s);
        if (sema < 0 || AddDrv(&smb_dev) < 0) {
                return MODULE_NO_RESIDENT_END;
        }
        return MODULE_RESIDENT_END;
}
