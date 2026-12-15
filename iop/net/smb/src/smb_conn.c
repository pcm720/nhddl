/*
 * The connection to the SMB share, shared by smb_ioman.irx and smb_fhi.irx:
 * usmb2 on its tiny TCP/IP stack, over smap.irx and ministack.irx.
 */
#include <fcntl.h>
#include <stdio.h>
#include <sysclib.h>
#include <thbase.h>

#include "ip.h"
#include "tcp.h"
#include "usmb2.h"
#include "slip.h"
#include "ps2iop-compat.h"
#include "smb_conn.h"

/* From ministack; avoid pulling mstack.h (ntohs clash with ps2iop-compat). */
void ip_set_tcp_handler(int (*handler)(const uint8_t *hdr, uint16_t hdr_len));

/* The IP packets are built in, and received to, ps2smap's outgoing frame */
#define BUF_SIZE 1500
static tcp_context_t tcp;

static uint32_t ip, mask = 0xffffff00, gw, srv;
/* Copies: argv is gone once _start() returns */
static char user[32], pass[32], share[64];

struct usmb2_context *smb;

/* Clear ministack TCP hook before this IRX unloads on connect failure. */
static void smb_disconnect(void)
{
        usmb2_tcp = NULL;
        ip_set_tcp_handler(NULL);
}

static uint32_t parse_ip(const char *s)
{
        uint32_t v = 0, part = 0;

        for (; *s; s++) {
                if (*s == '.') {
                        v = (v << 8) | part;
                        part = 0;
                } else {
                        part = part * 10 + (*s - '0');
                }
        }
        return (v << 8) | part;
}

/* The arguments: an address, or a string of size - 1 characters at most */
static const struct {
        char name[7];
        uint8_t size;
        void *dst;
} args[] = {
        { "ip=",    0, &ip },
        { "mask=",  0, &mask },
        { "gw=",    0, &gw },
        { "srv=",   0, &srv },
        { "user=",  sizeof(user), user },
        { "pass=",  sizeof(pass), pass },
        { "share=", sizeof(share), share },
};

void smb_args(int argc, char *argv[])
{
        int i, j, n;

        for (i = 1; i < argc; i++) {
                for (j = 0; j < (int)(sizeof(args) / sizeof(args[0])); j++) {
                        n = strlen(args[j].name);
                        if (strncmp(argv[i], args[j].name, n)) {
                                continue;
                        }
                        if (args[j].size) {
                                strncpy(args[j].dst, &argv[i][n], args[j].size - 1);
                        } else {
                                *(uint32_t *)args[j].dst = parse_ip(&argv[i][n]);
                        }
                        break;
                }
        }
}

int smb_connect(void)
{
        iop_sys_clock_t t;
        char unc[96];
        int rc, attempt;

        sprintf(unc, "\\\\%d.%d.%d.%d\\%s", (int)(srv >> 24), (int)(srv >> 16) & 0xff, (int)(srv >> 8) & 0xff, (int)srv & 0xff, share);

        for (attempt = 1; attempt <= 5; attempt++) {
                tcp.ip.pkt = ps2smap_pkt_buffer();
                tcp.ip.pkt_size = BUF_SIZE;
                tcp.ip.saddr = htonl(ip);
                tcp.ip.daddr = htonl(srv);
                /* A new port each time, the server may still have the last one */
                GetSystemTime(&t);
                tcp.src_port = htons(40000 + (t.lo & 0x3fff));
                tcp.dst_port = htons(445);
                /* Before ps2smap_init(): its receive handler reads the port */
                ps2smap_set_port(&tcp.src_port);
                if (ps2smap_init(ip, mask, gw)) {
                        smb_disconnect();
                        goto retry;
                }

                if (tcp_connect(&tcp) < 0) {
                        printf("smb: no connection to %s (%d/5)\n", unc, attempt);
                        smb_disconnect();
                        goto retry;
                }
                usmb2_tcp = &tcp;
                smb = usmb2_init_context(0, user, pass);
                if (smb == NULL) {
                        printf("smb: login as %s failed (%d/5)\n", user, attempt);
                        smb_disconnect();
                        goto retry;
                }
                rc = usmb2_treeconnect(smb, unc);
                if (rc) {
                        printf("smb: tree connect to %s failed (%d/5)\n", unc, attempt);
                        free(smb);
                        smb = NULL;
                        smb_disconnect();
                        goto retry;
                }
                return 0;
        retry:
                if (attempt < 5) {
                        DelayThread(1000 * 1000);
                }
        }
        return -1;
}

int smb_normalize_path(const char *path, char *name)
{
        int i;

        if (!path || !name) {
                return -1;
        }
        while (*path == '/' || *path == '\\') {
                path++;
        }
        if (strlen(path) > SMB_NAME_MAX) {
                printf("smb: path too long: %s\n", path);
                return -1;
        }
        for (i = 0; path[i]; i++) {
                name[i] = path[i] == '/' ? '\\' : path[i];
        }
        name[i] = 0;
        return 0;
}

uint8_t *smb_open(const char *path, int mode)
{
        char name[SMB_NAME_MAX + 1];

        if (smb_normalize_path(path, name)) {
                return NULL;
        }
        return usmb2_open(smb, name, mode);
}

/* The most one READ/WRITE asks for: what usmb2 can take at once */
#ifdef USMB2_FEATURE_DIRECT_READ
#define IO_MAX 65536
#else
#define IO_MAX 2048
#endif

int smb_pread(uint8_t *fid, void *buf, int count, uint64_t offset)
{
        int done, n, rc;

        for (done = 0; done < count; done += rc) {
                n = count - done > IO_MAX ? IO_MAX : count - done;
                rc = usmb2_pread(smb, fid, (uint8_t *)buf + done, n, offset + done);
                if (rc <= 0 || rc > n) {
                        return done ? done : -1;
                }
                if (rc < n) {
                        return done + rc;
                }
        }
        return done;
}

#ifdef USMB2_FEATURE_WRITE
int smb_pwrite(uint8_t *fid, const void *buf, int count, uint64_t offset)
{
        int done, n, rc;

        for (done = 0; done < count; done += rc) {
                n = count - done > IO_MAX ? IO_MAX : count - done;
                rc = usmb2_pwrite(smb, fid, (uint8_t *)buf + done, n, offset + done);
                if (rc <= 0 || rc > n) {
                        return done ? done : -1;
                }
                if (rc < n) {
                        return done + rc;
                }
        }
        return done;
}
#endif
