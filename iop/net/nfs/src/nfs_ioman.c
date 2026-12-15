/*
 * nfs_ioman.irx: the "nfs:" iomanX device for the loader.
 * nfs:/DVD/game.iso is DVD/game.iso in the export.
 *
 * Arguments: ip= mask= gw= srv= export= uid= gid=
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

#include "unfs4.h"
#include "ps2iop-compat.h"
#include "nfs_conn.h"

IRX_ID("nfs_ioman", 1, 0);

#define MAX_FILES 4
#define MAX_DIRS 4
#define NFS_NAME_MAX 255

static struct {
        uint8_t *fid;
        int64_t pos, size;
} files[MAX_FILES];

static struct {
        struct unfs4_dir *dir;
} dirs[MAX_DIRS];

static int sema;

static int nfs_nop(void)
{
        return 0;
}

static int nfs_eio(void)
{
        return -EIO;
}

static int ensure_conn(void)
{
        if (nfs == NULL && nfs_connect()) {
                return -EIO;
        }
        return 0;
}

static const char *skip_slashes(const char *name)
{
        while (*name == '/') {
                name++;
        }
        return name;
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

static void fill_stat_from_attr(iox_stat_t *st, const struct unfs4_attr *attr)
{
        memset(st, 0, sizeof(*st));
        st->mode = (attr->type == NF4DIR) ? FIO_S_IFDIR : FIO_S_IFREG;
        st->size = (unsigned int)(attr->size & 0xffffffffu);
        st->hisize = (unsigned int)(attr->size >> 32);
}

static int nfs_dev_open(iomanX_iop_file_t *f, const char *name, int flags, int mode)
{
        int i, rc = -EMFILE;
        int omode = fio_to_open_mode(flags);
        (void)mode;

        name = skip_slashes(name);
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
        files[i].fid = nfs_open(name, omode);
        if (files[i].fid == NULL) {
                rc = (flags & FIO_O_CREAT) ? -EIO : -ENOENT;
                goto out;
        }
        if ((flags & FIO_O_TRUNC) && (omode & (O_WRONLY | O_RDWR))) {
                unfs4_truncate(nfs, files[i].fid, 0);
                files[i].size = 0;
        } else {
                files[i].size = unfs4_size(nfs, files[i].fid);
                if (files[i].size < 0) {
                        files[i].size = 0;
                }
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

static int nfs_dev_close(iomanX_iop_file_t *f)
{
        typeof(files[0]) *file = f->privdata;

        WaitSema(sema);
        unfs4_close(nfs, file->fid);
        file->fid = NULL;
        SignalSema(sema);
        return 0;
}

static int nfs_dev_read(iomanX_iop_file_t *f, void *buf, int size)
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
        rc = nfs_pread(file->fid, buf, size, file->pos);
        SignalSema(sema);
        if (rc < 0) {
                return -EIO;
        }
        file->pos += rc;
        return rc;
}

static int nfs_dev_write(iomanX_iop_file_t *f, void *buf, int size)
{
        typeof(files[0]) *file = f->privdata;
        int rc;

        if (size <= 0) {
                return 0;
        }
        WaitSema(sema);
        rc = nfs_pwrite(file->fid, buf, size, file->pos);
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

static s64 nfs_dev_lseek64(iomanX_iop_file_t *f, s64 offset, int whence)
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

static int nfs_dev_lseek(iomanX_iop_file_t *f, int offset, int whence)
{
        return nfs_dev_lseek64(f, offset, whence);
}

static int nfs_dev_dopen(iomanX_iop_file_t *f, const char *name)
{
        int i, rc = -EMFILE;

        name = skip_slashes(name);
        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        for (i = 0; i < MAX_DIRS; i++) {
                if (dirs[i].dir == NULL) {
                        break;
                }
        }
        if (i == MAX_DIRS) {
                goto out;
        }
        dirs[i].dir = unfs4_opendir(nfs, name);
        if (dirs[i].dir == NULL) {
                rc = -ENOENT;
                goto out;
        }
        f->privdata = &dirs[i];
        rc = 0;
out:
        SignalSema(sema);
        return rc;
}

static int nfs_dev_dclose(iomanX_iop_file_t *f)
{
        typeof(dirs[0]) *d = f->privdata;

        WaitSema(sema);
        unfs4_closedir(nfs, d->dir);
        d->dir = NULL;
        SignalSema(sema);
        return 0;
}

static int nfs_dev_dread(iomanX_iop_file_t *f, iox_dirent_t *de)
{
        typeof(dirs[0]) *d = f->privdata;
        struct unfs4_dirent *e;

        WaitSema(sema);
        e = unfs4_readdir(nfs, d->dir);
        if (e == NULL) {
                SignalSema(sema);
                return 0;
        }
        fill_stat_from_attr(&de->stat, &e->attr);
        strncpy(de->name, e->name ? e->name : "", sizeof(de->name) - 1);
        de->name[sizeof(de->name) - 1] = 0;
        SignalSema(sema);
        return 1;
}

static int nfs_dev_getstat(iomanX_iop_file_t *f, const char *name, iox_stat_t *stat)
{
        struct unfs4_attr attr;
        int rc = -ENOENT;
        (void)f;

        name = skip_slashes(name);
        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (name[0] == '\0') {
                memset(stat, 0, sizeof(*stat));
                stat->mode = FIO_S_IFDIR;
                rc = 0;
                goto out;
        }
        if (unfs4_stat(nfs, name, &attr) == 0) {
                fill_stat_from_attr(stat, &attr);
                rc = 0;
        }
out:
        SignalSema(sema);
        return rc;
}

static int nfs_dev_mkdir(iomanX_iop_file_t *f, const char *name, int mode)
{
        int rc;
        (void)f;
        (void)mode;

        name = skip_slashes(name);
        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (name[0] == '\0') {
                rc = -EINVAL;
                goto out;
        }
        rc = unfs4_mkdir(nfs, name) ? -EIO : 0;
out:
        SignalSema(sema);
        return rc;
}

static int nfs_dev_remove(iomanX_iop_file_t *f, const char *name)
{
        int rc;
        (void)f;

        name = skip_slashes(name);
        WaitSema(sema);
        if (ensure_conn()) {
                rc = -EIO;
                goto out;
        }
        if (name[0] == '\0') {
                rc = -EINVAL;
                goto out;
        }
        rc = unfs4_unlink(nfs, name) ? -EIO : 0;
out:
        SignalSema(sema);
        return rc;
}

static int nfs_dev_rmdir(iomanX_iop_file_t *f, const char *name)
{
        return nfs_dev_remove(f, name);
}

static iomanX_iop_device_ops_t nfs_ops = {
        (void *)nfs_nop, /* init */
        (void *)nfs_nop, /* deinit */
        (void *)nfs_eio, /* format */
        nfs_dev_open,
        nfs_dev_close,
        nfs_dev_read,
        nfs_dev_write,
        nfs_dev_lseek,
        (void *)nfs_eio, /* ioctl */
        nfs_dev_remove,
        nfs_dev_mkdir,
        nfs_dev_rmdir,
        nfs_dev_dopen,
        nfs_dev_dclose,
        nfs_dev_dread,
        nfs_dev_getstat,
        (void *)nfs_eio, /* chstat */
        (void *)nfs_eio, /* rename */
        (void *)nfs_eio, /* chdir */
        (void *)nfs_eio, /* sync */
        (void *)nfs_eio, /* mount */
        (void *)nfs_eio, /* umount */
        nfs_dev_lseek64,
        (void *)nfs_eio, /* devctl */
        (void *)nfs_eio, /* symlink */
        (void *)nfs_eio, /* readlink */
        (void *)nfs_eio, /* ioctl2 */
};

static iomanX_iop_device_t nfs_dev = {
        "nfs", IOP_DT_FSEXT | IOP_DT_FS, 1, "nfs", &nfs_ops
};

int _start(int argc, char *argv[])
{
        iop_sema_t s = { 0, 0, 1, 1 };

        nfs_args(argc, argv);
        if (nfs_connect()) {
                return MODULE_NO_RESIDENT_END;
        }
        sema = CreateSema(&s);
        if (sema < 0 || AddDrv(&nfs_dev) < 0) {
                return MODULE_NO_RESIDENT_END;
        }
        return MODULE_RESIDENT_END;
}
