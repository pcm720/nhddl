#ifndef DEVICES_DHCP_NETINFO_H
#define DEVICES_DHCP_NETINFO_H

#include <stdint.h>

// Shared EE/IOP lease result.
// The EE must allocate a buffer in IOP heap, pass the
// address as buf=0x... to dhcp.irx, then copy it back with sceSifGetOtherData
// after the module returns MODULE_NO_RESIDENT_END.
typedef struct {
  uint32_t status; // DHCP_STATUS_OK or DHCP_STATUS_ERR_*
  uint32_t ip;     // host-order a<<24|b<<16|c<<8|d
  uint32_t mask;
  uint32_t gw;
} dhcp_netinfo_t;

// Possible return values
#define DHCP_STATUS_OK          0
#define DHCP_STATUS_ERR_ARG     1
#define DHCP_STATUS_ERR_INIT    2
#define DHCP_STATUS_ERR_TIMEOUT 3
#define DHCP_STATUS_ERR_NAK     4

#endif
