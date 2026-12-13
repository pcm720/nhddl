#include "dhcp.h"
#include "main.h"
#include "smap.h"

#include <sysclib.h>
#include <thbase.h>
#include <thevent.h>

static uint8_t g_mac[6];
static uint32_t g_xid;
static int g_ef = -1;
static int g_expect_type; // DHCP_OFFER or DHCP_ACK while waiting
static int g_got_reply;   // Used to ignore duplicate replies for the same wait
static uint32_t g_yiaddr;
static uint32_t g_server_id;
static uint32_t g_mask;
static uint32_t g_gw;

// FIFO read buffer: 2 bytes of UDP checksum + DHCP body (see dhcp_rx_cb).
// g_rx_msg points at the DHCP payload inside that buffer.
static uint8_t g_rx_fifo[(2 + DHCP_MSG_SIZE + 3) & ~3u] __attribute__((aligned(4)));
#define g_rx_msg (g_rx_fifo + 2)

static inline uint16_t htons16(uint16_t n) { return (uint16_t)(((n & 0xff) << 8) | ((n & 0xff00) >> 8)); }

static inline uint32_t htonl32(uint32_t n) {
  return ((n & 0x000000ffu) << 24) | ((n & 0x0000ff00u) << 8) | ((n & 0x00ff0000u) >> 8) | ((n & 0xff000000u) >> 24);
}

static uint16_t ip_checksum(const ip_hdr_t *ip) {
  const uint16_t *data = (const uint16_t *)ip;
  uint32_t csum = 0;
  int count = 10;

  while (count--)
    csum += *data++;
  csum = (csum >> 16) + (csum & 0xffff);
  csum = (csum >> 16) + (csum & 0xffff);
  return (uint16_t)(~csum & 0xffff);
}

static uint32_t ip_from_bytes(const uint8_t *b) { return IP_ADDR(b[0], b[1], b[2], b[3]); }

static void ip_to_bytes(uint32_t ip, uint8_t *b) {
  b[0] = (uint8_t)((ip >> 24) & 0xff);
  b[1] = (uint8_t)((ip >> 16) & 0xff);
  b[2] = (uint8_t)((ip >> 8) & 0xff);
  b[3] = (uint8_t)(ip & 0xff);
}

// Parse DHCP options (TLV) after the magic cookie.
static const uint8_t *dhcp_find_option(const uint8_t *opts, int opts_len, uint8_t code, int *out_len) {
  int i = 0;

  while (i < opts_len) {
    uint8_t c = opts[i++];
    uint8_t len;

    if (c == DHCP_OPT_PAD)
      continue;
    if (c == DHCP_OPT_END)
      break;
    if (i >= opts_len)
      break;
    len = opts[i++];
    if (i + len > opts_len)
      break;
    if (c == code) {
      *out_len = len;
      return &opts[i];
    }
    i += len;
  }
  return NULL;
}

static unsigned int dhcp_alarm_cb(void *arg) {
  (void)arg;
  iSetEventFlag(g_ef, EF_TIMEOUT);
  return 0;
}

// SMAP RX callback, runs on the SMAP driver thread
static int dhcp_rx_cb(uint16_t len, const uint8_t *hdr, uint16_t hdr_len) {
  const rx_hdr_t *rh;
  const uint8_t *opts;
  const uint8_t *opt;
  uint16_t body_len;
  uint16_t fifo_bytes;
  uint32_t magic;
  uint32_t xid_be;
  int opts_len;
  int opt_len = 0;
  uint8_t msg_type;

  if (len < DHCP_BODY_OFFSET + 240 || hdr_len < sizeof(rx_hdr_t))
    return -1;

  rh = (const rx_hdr_t *)hdr;
  if (htons16(rh->eth.type) != ETH_TYPE_IPV4 || rh->ip.proto != IP_PROTO_UDP || htons16(rh->udp.dport) != DHCP_CLIENT_PORT)
    return -1;

  body_len = len - DHCP_BODY_OFFSET;
  if (body_len > DHCP_MSG_SIZE)
    body_len = DHCP_MSG_SIZE;

  // DHCP starts at frame offset 42 (not 4-byte aligned).
  // SMAP FIFO DMA requires an aligned seek, so we copy offset 40+ (last 2 UDP bytes + DHCP) into g_rx_fifo;
  // g_rx_msg skips UDP bytes.
  fifo_bytes = (uint16_t)(2 + body_len);
  if (fifo_bytes > sizeof(g_rx_fifo))
    fifo_bytes = sizeof(g_rx_fifo);
  smap_fifo_read(DHCP_FIFO_OFF, g_rx_fifo, (fifo_bytes + 3) & ~3u);

  if (g_rx_msg[0] != DHCP_OP_BOOTREPLY || g_rx_msg[1] != DHCP_HTYPE_ETH || g_rx_msg[2] != DHCP_HLEN_ETH)
    return 0;

  xid_be = htonl32(g_xid);
  if (memcmp(&g_rx_msg[4], &xid_be, 4) != 0 || memcmp(&g_rx_msg[28], g_mac, 6) != 0)
    return 0;

  memcpy(&magic, &g_rx_msg[236], 4);
  if (htonl32(magic) != DHCP_MAGIC)
    return 0;

  opts = &g_rx_msg[240];
  opts_len = (int)body_len - 240;
  opt = dhcp_find_option(opts, opts_len, DHCP_OPT_MSG_TYPE, &opt_len);
  if (!opt || opt_len < 1)
    return 0;

  msg_type = opt[0];
  if (msg_type != g_expect_type && !(g_expect_type == DHCP_ACK && msg_type == DHCP_NAK)) {
    M_DEBUG("rx: msg type %u want %d\n", msg_type, g_expect_type);
    return 0;
  }
  // Retransmits can yield duplicate Offers/ACKs, keep the first received
  if (g_got_reply)
    return 0;

  g_yiaddr = ip_from_bytes(&g_rx_msg[16]); // yiaddr

  opt = dhcp_find_option(opts, opts_len, DHCP_OPT_SERVER_ID, &opt_len);
  if (opt && opt_len >= 4)
    g_server_id = ip_from_bytes(opt);

  opt = dhcp_find_option(opts, opts_len, DHCP_OPT_SUBNET_MASK, &opt_len);
  if (opt && opt_len >= 4)
    g_mask = ip_from_bytes(opt);

  opt = dhcp_find_option(opts, opts_len, DHCP_OPT_ROUTER, &opt_len);
  if (opt && opt_len >= 4)
    g_gw = ip_from_bytes(opt);

  if (msg_type == DHCP_NAK)
    g_expect_type = DHCP_NAK;

  g_got_reply = 1;
  M_DEBUG("rx: accepted type %u yiaddr=0x%08lx\n", msg_type, (unsigned long)g_yiaddr);
  SetEventFlag(g_ef, EF_RX);
  return 0;
}

// Build eth+ip+udp+dhcp in one contiguous 4-byte-aligned buffer and transmit
static int dhcp_send(uint8_t msg_type, uint32_t requested_ip, uint32_t server_id) {
  uint8_t frame[DHCP_FRAME_BUF] __attribute__((aligned(4)));
  eth_hdr_t *eth = (eth_hdr_t *)frame;
  ip_hdr_t *ip = (ip_hdr_t *)(frame + 14);
  udp_hdr_t *udp = (udp_hdr_t *)(frame + 34);
  uint8_t *msg = frame + 42;
  uint8_t *opt;
  uint16_t udp_len = (uint16_t)(sizeof(udp_hdr_t) + DHCP_MSG_SIZE);
  uint16_t ip_len = (uint16_t)(sizeof(ip_hdr_t) + udp_len);
  uint32_t xid_be;
  uint16_t flags;
  uint32_t magic;

  memset(frame, 0, sizeof(frame));

  memset(eth->dst, 0xff, 6);
  memcpy(eth->src, g_mac, 6);
  eth->type = htons16(ETH_TYPE_IPV4);

  // Source IP is 0.0.0.0
  // Destination IP is broadcast
  ip->hlen = 0x45;
  ip->len = htons16(ip_len);
  ip->ttl = 64;
  ip->proto = IP_PROTO_UDP;
  memset(ip->dst, 0xff, 4);
  ip->csum = ip_checksum(ip);

  udp->sport = htons16(DHCP_CLIENT_PORT);
  udp->dport = htons16(DHCP_SERVER_PORT);
  udp->len = htons16(udp_len);

  msg[0] = DHCP_OP_BOOTREQUEST;
  msg[1] = DHCP_HTYPE_ETH;
  msg[2] = DHCP_HLEN_ETH;
  xid_be = htonl32(g_xid);
  memcpy(&msg[4], &xid_be, 4);
  // Set BROADCAST flag
  flags = htons16(DHCP_FLAG_BROADCAST);
  memcpy(&msg[10], &flags, 2);
  memcpy(&msg[28], g_mac, 6); // chaddr

  magic = htonl32(DHCP_MAGIC);
  memcpy(&msg[236], &magic, 4);
  opt = &msg[240];
  *opt++ = DHCP_OPT_MSG_TYPE;
  *opt++ = 1;
  *opt++ = msg_type;

  *opt++ = DHCP_OPT_CLIENT_ID;
  *opt++ = 7;
  *opt++ = DHCP_HTYPE_ETH;
  memcpy(opt, g_mac, 6);
  opt += 6;

  if (msg_type == DHCP_REQUEST) {
    if (requested_ip) {
      *opt++ = DHCP_OPT_REQUESTED_IP;
      *opt++ = 4;
      ip_to_bytes(requested_ip, opt);
      opt += 4;
    }
    if (server_id) {
      *opt++ = DHCP_OPT_SERVER_ID;
      *opt++ = 4;
      ip_to_bytes(server_id, opt);
      opt += 4;
    }
  }

  *opt++ = DHCP_OPT_PARAM_LIST;
  *opt++ = 2;
  *opt++ = DHCP_OPT_SUBNET_MASK;
  *opt++ = DHCP_OPT_ROUTER;
  *opt++ = DHCP_OPT_END;

  return smap_transmit(frame, DHCP_FRAME_SIZE, NULL, 0);
}

static int dhcp_wait_reply(int expect_type, uint32_t timeout_us) {
  iop_sys_clock_t clock;
  u32 bits = 0;

  g_expect_type = expect_type;
  g_got_reply = 0;
  ClearEventFlag(g_ef, ~(EF_RX | EF_TIMEOUT));
  USec2SysClock(timeout_us, &clock);
  SetAlarm(&clock, dhcp_alarm_cb, NULL);
  WaitEventFlag(g_ef, EF_RX | EF_TIMEOUT, WEF_OR | WEF_CLEAR, &bits);
  CancelAlarm(dhcp_alarm_cb, NULL);

  if (!(bits & EF_RX))
    return DHCP_STATUS_ERR_TIMEOUT;
  if (g_expect_type == DHCP_NAK)
    return DHCP_STATUS_ERR_NAK;
  return DHCP_STATUS_OK;
}

// Send + wait with retries. Same xid is kept across retransmits
static int dhcp_exchange(uint8_t send_type, int expect_type, uint32_t req_ip, uint32_t server_id) {
  int i;

  for (i = 0; i < DHCP_RETRIES; i++) {
    uint32_t timeout = DHCP_TIMEOUT_US;
    int ret;

    if (send_type == DHCP_DISCOVER) {
      M_DEBUG("DISCOVER try %d xid=0x%08lx wait=%luus\n", i, (unsigned long)g_xid, (unsigned long)timeout);
      g_yiaddr = 0;
      g_server_id = 0;
      g_mask = 0;
      g_gw = 0;
    } else {
      M_DEBUG("REQUEST try %d wait=%luus\n", i, (unsigned long)timeout);
    }

    if (dhcp_send(send_type, req_ip, server_id) != 0)
      return DHCP_STATUS_ERR_INIT;

    ret = dhcp_wait_reply(expect_type, timeout);
    if (ret == DHCP_STATUS_OK) {
      if (expect_type != DHCP_OFFER || g_yiaddr != 0)
        return DHCP_STATUS_OK;
    }
    if (ret == DHCP_STATUS_ERR_NAK)
      return ret;
  }
  return DHCP_STATUS_ERR_TIMEOUT;
}

int dhcp_request(dhcp_netinfo_t *out) {
  iop_event_t ev;
  int ret;

  memset(out, 0, sizeof(*out));
  out->status = DHCP_STATUS_ERR_INIT;

  if (SMAPGetMACAddress(g_mac) != 0)
    return out->status;

  // Try deriving xid from MAC
  g_xid = ((uint32_t)g_mac[2] << 24) | ((uint32_t)g_mac[3] << 16) | ((uint32_t)g_mac[4] << 8) | (uint32_t)g_mac[5];
  if (g_xid == 0)
    g_xid = 0x1234abcd;

  ev.attr = 0;
  ev.option = 0;
  ev.bits = 0;
  g_ef = CreateEventFlag(&ev);
  if (g_ef < 0)
    return out->status;

  smap_register_rx_callback(dhcp_rx_cb, DHCP_HDR_PREREAD);

  ret = dhcp_exchange(DHCP_DISCOVER, DHCP_OFFER, 0, 0);
  if (ret != DHCP_STATUS_OK) {
    M_PRINTF("DISCOVER failed (%d)\n", ret);
    goto done;
  }
  M_DEBUG("OFFER ip=0x%08lx server=0x%08lx\n", (unsigned long)g_yiaddr, (unsigned long)g_server_id);

  ret = dhcp_exchange(DHCP_REQUEST, DHCP_ACK, g_yiaddr, g_server_id);
  if (ret != DHCP_STATUS_OK) {
    M_PRINTF("REQUEST failed (%d)\n", ret);
    goto done;
  }

  if (g_mask == 0)
    g_mask = IP_ADDR(255, 255, 255, 0);

  out->status = DHCP_STATUS_OK;
  out->ip = g_yiaddr;
  out->mask = g_mask;
  out->gw = g_gw;
  M_PRINTF("bound %d.%d.%d.%d mask %d.%d.%d.%d gw %d.%d.%d.%d\n", (int)((g_yiaddr >> 24) & 0xff), (int)((g_yiaddr >> 16) & 0xff),
           (int)((g_yiaddr >> 8) & 0xff), (int)(g_yiaddr & 0xff), (int)((g_mask >> 24) & 0xff), (int)((g_mask >> 16) & 0xff),
           (int)((g_mask >> 8) & 0xff), (int)(g_mask & 0xff), (int)((g_gw >> 24) & 0xff), (int)((g_gw >> 16) & 0xff), (int)((g_gw >> 8) & 0xff),
           (int)(g_gw & 0xff));

done:
  if (out->status != DHCP_STATUS_OK)
    out->status = ret;
  // Clear RX callback before unload, module code must not remain registered after the module unloads
  smap_register_rx_callback(NULL, 0);
  if (g_ef >= 0) {
    DeleteEventFlag(g_ef);
    g_ef = -1;
  }
  return out->status;
}
