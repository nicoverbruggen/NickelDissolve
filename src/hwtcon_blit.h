#ifndef NDS_HWTCON_BLIT_H
#define NDS_HWTCON_BLIT_H

#include <stdint.h>

// Optional support for Nickel's tracked, single-rectangle MediaTek updates.
bool nds_blit_install(const char *library, int (*ioctl_fn)(int, unsigned long, void *));
bool nds_blit_defer(uintptr_t caller, int fd, uint32_t marker, unsigned long submission);
bool nds_blit_pending(int fd, unsigned long request, const void *arg);
void nds_blit_waited();

#endif
