#ifndef DHCP_H
#define DHCP_H

#include "result.h"

#define IP_ADDR(a, b, c, d) (((uint8_t)(a) << 24) | ((uint8_t)(b) << 16) | ((uint8_t)(c) << 8) | (uint8_t)(d))

#define ETH_TYPE_IPV4 0x0800
#define IP_PROTO_UDP 0x11
#define DHCP_CLIENT_PORT 68
#define DHCP_SERVER_PORT 67

#define DHCP_OP_BOOTREQUEST 1
#define DHCP_OP_BOOTREPLY 2
#define DHCP_HTYPE_ETH 1
#define DHCP_HLEN_ETH 6
#define DHCP_MAGIC 0x63825363
#define DHCP_FLAG_BROADCAST 0x8000

#define DHCP_OPT_PAD 0
#define DHCP_OPT_SUBNET_MASK 1
#define DHCP_OPT_ROUTER 3
#define DHCP_OPT_REQUESTED_IP 50
#define DHCP_OPT_MSG_TYPE 53
#define DHCP_OPT_SERVER_ID 54
#define DHCP_OPT_PARAM_LIST 55
#define DHCP_OPT_CLIENT_ID 61
#define DHCP_OPT_END 255

#define DHCP_DISCOVER 1
#define DHCP_OFFER 2
#define DHCP_REQUEST 3
#define DHCP_ACK 5
#define DHCP_NAK 6

#define DHCP_RETRIES 3
#define DHCP_TIMEOUT_US (4 * 1000 * 1000)    // Timeout before retransmitting the REQUEST
#define DHCP_MSG_SIZE 300                    // BOOTP minimum size
#define DHCP_HDR_PREREAD 44                  // eth(14)+ip(20)+udp(8)+2 for SMAP callback
#define DHCP_BODY_OFFSET 42                  // Start of DHCP inside the Ethernet frame
#define DHCP_FIFO_OFF 40                     // 4-byte-aligned FIFO read (see dhcp_rx_cb)
#define DHCP_FRAME_SIZE (42 + DHCP_MSG_SIZE) // Full TX frame length
#define DHCP_FRAME_BUF ((DHCP_FRAME_SIZE + 3) & ~3)

#define EF_RX (1 << 0)
#define EF_TIMEOUT (1 << 1)

typedef struct {
  uint8_t dst[6];
  uint8_t src[6];
  uint16_t type;
} __attribute__((packed)) eth_hdr_t;

typedef struct {
  uint8_t hlen;
  uint8_t tos;
  uint16_t len;
  uint16_t id;
  uint8_t flags;
  uint8_t frag_offset;
  uint8_t ttl;
  uint8_t proto;
  uint16_t csum;
  uint8_t src[4];
  uint8_t dst[4];
} __attribute__((packed)) ip_hdr_t;

typedef struct {
  uint16_t sport;
  uint16_t dport;
  uint16_t len;
  uint16_t csum;
} __attribute__((packed)) udp_hdr_t;

// First 42 bytes of a received frame (matches SMAP pre-read layout)
typedef struct {
  eth_hdr_t eth;
  ip_hdr_t ip;
  udp_hdr_t udp;
} __attribute__((packed)) rx_hdr_t;

// Runs DISCOVER-OFFER-REQUEST-ACK and writes the lease into out (must be on IOP heap to survive module unloading)
// Returns DHCP_STATUS_OK (0) if bound, else a nonzero DHCP_STATUS_ERR_* (declared in result.h)
int dhcp_request(dhcp_netinfo_t *out);

#endif
