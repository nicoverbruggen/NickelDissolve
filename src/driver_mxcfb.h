// NXP i.MX `mxcfb` e-ink driver: everything from the 2011 Touch to the Clara 2E.
//
// These request numbers encode 72, 68 or 64 bytes. Only the 72-byte interface can
// animate in a release build. See ABOUT.md for legacy kernel layout exceptions.

#ifndef NDS_DRIVER_MXCFB_H
#define NDS_DRIVER_MXCFB_H

#include "driver_common.h"

#ifdef __cplusplus
extern "C" {
#endif

// Libra 2 waveform IDs. REAGL and REAGLD are the log names for GLR16 and GLD16.
#define MX_WF_DU      1u
#define MX_WF_GL16    5u
#define MX_WF_REAGL   6u
#define MX_WF_REAGLD  7u
#define MX_WF_GLKW16 10u
#define MX_WF_AUTO  257u

const struct nds_platform *nds_mxcfb_match(unsigned long request);
bool        nds_mxcfb_wf_sweepable(const struct nds_platform *plat, uint32_t wf);
const char *nds_mxcfb_wf_name(uint32_t wf);
void        nds_mxcfb_sweep(int fd, const struct nds_platform *plat, const uint8_t *orig,
                            const struct nds_sweep_env *env);

#ifdef __cplusplus
}
#endif
#endif
