// MediaTek `hwtcon` e-ink driver: Clara BW, Clara Colour, Libra Colour, Elipsa 2E.
//
// Only HWTCON has a colour filter array (CFA) flag and a submission wait in this mod.
// Its waveform IDs differ from MXCFB. See the kernel sources linked in ABOUT.md.

#ifndef NDS_DRIVER_HWTCON_H
#define NDS_DRIVER_HWTCON_H

#include "driver_common.h"

#ifdef __cplusplus
extern "C" {
#endif

// hwtcon waveform ids, from KoboScreenMTK::idToWaveform in libkobo.
#define WF_DU      1u
#define WF_GL16    3u
#define WF_GLR16   4u
#define WF_A2      6u
#define WF_GCK16   8u    // also used for light strips on colour panels
#define WF_GLKW16  9u    // dark-mode reading turn (the GLR16 counterpart)
#define WF_GCC16  10u
#define WF_GLRC16 11u

const struct nds_platform *nds_hwtcon_match(unsigned long request);
bool        nds_hwtcon_wf_sweepable(uint32_t wf);
const char *nds_hwtcon_wf_name(uint32_t wf);
int         nds_hwtcon_trace_wait(int (*real_ioctl)(int, unsigned long, void *), int fd,
                                  unsigned long request, void *argp, const char *source, int number);
void        nds_hwtcon_sweep(int fd, const struct nds_platform *plat, const uint8_t *orig,
                             const struct nds_sweep_env *env);

#ifdef __cplusplus
}
#endif
#endif
