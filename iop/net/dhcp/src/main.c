#include <irx.h>
#include <loadcore.h>
#include <sysclib.h>

#include "dhcp.h"
#include "main.h"

// Minimal one-shot DHCP client (DISCOVER → OFFER → REQUEST → ACK)
// Only supports enough to bootstrap ministack with a leased address
IRX_ID(MODNAME, 0x1, 0x0);

static uint32_t parse_hex(const char *s) {
  uint32_t v = 0;

  if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
    s += 2;

  while (*s) {
    char c = *s++;
    v <<= 4;
    if (c >= '0' && c <= '9')
      v |= (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f')
      v |= (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F')
      v |= (uint32_t)(c - 'A' + 10);
    else
      return 0;
  }
  return v;
}

int _start(int argc, char *argv[]) {
  int i;
  dhcp_netinfo_t *out = NULL;

  for (i = 1; i < argc; i++) {
    M_DEBUG("argv[%d] = %s\n", i, argv[i]);
    if (!strncmp(argv[i], "buf=", 4))
      // Parse buf=0x........ from the EE (IOP address of dhcp_netinfo_t).
      out = (dhcp_netinfo_t *)parse_hex(&argv[i][4]);
  }

  if (out == NULL) {
    M_PRINTF("missing buf=<iop_addr>\n");
    return MODULE_NO_RESIDENT_END;
  }

  // Block until lease or timeout. Result is in *out.
  // Always non-resident so the EE can free IOP RAM before loading ministack
  dhcp_request(out);
  return MODULE_NO_RESIDENT_END;
}
