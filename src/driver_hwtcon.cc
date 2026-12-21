// MediaTek `hwtcon` e-ink driver. See driver_hwtcon.h.

#include <climits>
#include <cstdint>
#include <cstring>
#include <unistd.h>

#include "config.h"
#include "driver_hwtcon.h"
#include "util.h"
#include "hwtcon_blit.h"

// The flags at byte 28 include CFA_SKIP (0x8000) and a separate CFA mode field (0x7f00).
// The mod waits for submission by default, with no extra delay between strips.
static const struct nds_platform NDS_HWTCON = {
    "hwtcon", 0x4024462EUL, 0x40044637UL, 0xC008462FUL, 36, 28, 0x8000UL, 0x7f00UL, false, 0, 32, 0, true
};

const struct nds_platform *nds_hwtcon_match(unsigned long request) {
    return request == NDS_HWTCON.send ? &NDS_HWTCON : nullptr;
}

// Select likely reading updates. Nickel can send separate text and colour regions,
// and a dark GLKW16 request need not have passed a greyscale test.
bool nds_hwtcon_wf_sweepable(uint32_t wf) {
    if (nds_global_config_bool("nds_debug_sweep_any_waveform", false)) return wf != WF_GC16;
    return wf == WF_GL16 || wf == WF_GLR16 || wf == WF_GLKW16;
}

const char *nds_hwtcon_wf_name(uint32_t wf) {
    switch (wf) {
        case 0: return "INIT"; case WF_DU: return "DU"; case WF_GC16: return "GC16";
        case WF_GL16: return "GL16"; case WF_GLR16: return "GLR16"; case WF_A2: return "A2";
        case WF_GCK16: return "GCK16"; case WF_GLKW16: return "GLKW16"; case WF_GCC16: return "GCC16";
        case WF_GLRC16: return "GLRC16"; case 257: return "AUTO"; default: return "?";
    }
}

// Keep errno intact for strip failures and for Nickel. A failed clock read
// must never prevent an ioctl or turn a missing sample into a long wait.
static int timed_ioctl(int (*fn)(int, unsigned long, void *), int fd, unsigned long request,
                       void *arg, int *elapsed_us) {
    if (!elapsed_us) return fn(fd, request, arg);
    const int saved = errno;
    struct timespec start, end;
    const bool timed = clock_gettime(CLOCK_MONOTONIC, &start) == 0;
    errno = saved;
    const int rc = fn(fd, request, arg);
    const int error = errno;
    *elapsed_us = -1;
    if (timed && clock_gettime(CLOCK_MONOTONIC, &end) == 0) {
        const long long us = ((end.tv_sec - start.tv_sec) * 1000000000LL + end.tv_nsec - start.tv_nsec) / 1000;
        if (us >= 0 && us <= INT_MAX) *elapsed_us = (int)us;
    }
    errno = error;
    return rc;
}

static void log_wait(const char *source, int number, unsigned long request, uint32_t marker,
                     int elapsed_us, int rc) {
    const int error = errno;
    NDS_LOG("%s #%d WAIT_%s marker=%u elapsed_us=%d rc=%d errno=%d", source, number,
            request == NDS_HWTCON.wait_cmpl ? "COMPLETE" : "SUBMISSION", marker, elapsed_us, rc, rc < 0 ? error : 0);
    errno = error;
}

// Both waits start with a marker. Capture it before the driver can write back to the argument.
int nds_hwtcon_trace_wait(int (*real_ioctl)(int, unsigned long, void *), int fd,
                          unsigned long request, void *argp, const char *source, int number) {
    const uint32_t marker = nds_rd32((const uint8_t *)argp, 0);
    int elapsed_us;
    const int rc = timed_ioctl(real_ioctl, fd, request, argp, &elapsed_us);
    log_wait(source, number, request, marker, elapsed_us, rc);
    return rc;
}

// Divide the original rectangle into partial updates.
void nds_hwtcon_sweep(int fd, const struct nds_platform *plat, const uint8_t *orig,
                      const struct nds_sweep_env *env, uintptr_t caller,
                      struct nds_hwtcon_timing *timing) {
    if (timing) timing->count = 0;
    if (!plat || !orig || !env || !env->real_ioctl) return;

    const uint32_t M  = nds_rd32(orig, OFF_MARKER);
    const uint32_t x0 = nds_rd32(orig, OFF_LEFT), y0 = nds_rd32(orig, OFF_TOP);
    const uint32_t W  = nds_rd32(orig, OFF_WIDTH), H = nds_rd32(orig, OFF_HEIGHT);
    const int N = env->bands < 2 ? 2 : (env->bands > 32 ? 32 : env->bands);
    const uint32_t sw = W / (uint32_t)N;

    uint8_t v[64];
    if (plat->size > sizeof(v) || sw == 0) { env->real_ioctl(fd, plat->send, (void *)orig); return; }

    // Ask the driver to skip per-strip colour processing to reduce visible seams.
    const uint32_t cfa_skip = env->cfa_skip ? plat->cfa_skip : 0u;

    // Optional experiment after idle. The submission wait need not cover panel power-up.
    if (env->prewarm_ms > 0 && env->idle_any_us >= (uint64_t)env->prewarm_ms * 1000ull) {
        memcpy(v, orig, plat->size);
        const uint32_t lx = env->rtl ? (x0 + W - NDS_PREWARM_PX) : x0;
        nds_wr32(v, OFF_TOP, y0);   nds_wr32(v, OFF_LEFT, lx);
        nds_wr32(v, OFF_WIDTH, NDS_PREWARM_PX); nds_wr32(v, OFF_HEIGHT, H);
        nds_wr32(v, OFF_UPDMODE, UPD_PARTIAL);
        if (env->strip_wf) nds_wr32(v, OFF_WAVEFORM, env->strip_wf);
        if (cfa_skip) nds_wr32(v, plat->flags_off, nds_rd32(v, plat->flags_off) | cfa_skip);
        const uint32_t mk = *env->ephemeral_marker + 0x200u;   // clear of the strip markers below
        nds_wr32(v, OFF_MARKER, mk);
        const uint64_t st0 = nds_now_us();
        const int rc = env->real_ioctl(fd, plat->send, v);
        if (rc >= 0) { uint32_t wm = mk; env->real_ioctl(fd, plat->wait_sub, &wm); }
        if (nds_verbose_enabled)
            NDS_LOG("PREWARM [hwtcon] idle_any=%lums -> %dpx %s-edge (rc=%d) sliver=%luus, then warm sweep",
                    (unsigned long)(env->idle_any_us / 1000ull), NDS_PREWARM_PX,
                    env->rtl ? "right" : "left", rc, (unsigned long)(nds_now_us() - st0));
    }

    if (timing) {
        timing->first_marker = *env->ephemeral_marker;
        timing->final_marker = M;
        timing->idle_ms = env->idle_any_us / 1000;
        timing->count = N;
    }
    bool m_ok = false;
    for (int k = 0; k < N; k++) {
        const int col = env->rtl ? (N - 1 - k) : k;
        const uint32_t left  = x0 + (uint32_t)col * sw;
        const uint32_t width = (col == N - 1) ? (x0 + W - left) : sw;   // last column takes the remainder
        const bool last = (k == N - 1);

        memcpy(v, orig, plat->size);
        nds_wr32(v, OFF_TOP, y0);    nds_wr32(v, OFF_LEFT, left);
        nds_wr32(v, OFF_WIDTH, width); nds_wr32(v, OFF_HEIGHT, H);
        nds_wr32(v, OFF_UPDMODE, UPD_PARTIAL);
        if (env->strip_wf) nds_wr32(v, OFF_WAVEFORM, env->strip_wf);
        if (cfa_skip) nds_wr32(v, plat->flags_off, nds_rd32(v, plat->flags_off) | cfa_skip);
        // The last strip carries Nickel's marker M (the strips ARE the final render); earlier strips
        // get throwaway ephemeral markers.
        const uint32_t mk = last ? M : (*env->ephemeral_marker + (uint32_t)k);
        nds_wr32(v, OFF_MARKER, mk);

        if (timing) timing->wait_us[k] = -2;  // no local wait on failure or handoff
        if (timed_ioctl(env->real_ioctl, fd, plat->send, v, timing ? &timing->send_us[k] : nullptr) < 0) {
            nds_log_strip_failure(plat->name, k + 1, N, mk, nds_rd32(v, OFF_WAVEFORM));
            continue;
        }
        if (mk == M) m_ok = true;

        // The driver can signal submission before it starts driving the panel.
        const unsigned long wait = env->wait_complete ? plat->wait_cmpl : plat->wait_sub;
        uint32_t md[2] = { mk, 0 };   // submission reads only the marker
        static int traced = 0;
        if (last && !env->wait_complete && nds_blit_defer(caller, fd, mk, wait)) {
            if (nds_verbose_enabled && traced < 40)
                NDS_LOG("final-strip #%d deferred WAIT_SUBMISSION marker=%u", ++traced, mk);
        } else {
            const int rc = timed_ioctl(env->real_ioctl, fd, wait, md, timing ? &timing->wait_us[k] : nullptr);
            if (last && timing && traced < 40)
                log_wait("final-strip", ++traced, wait, mk, timing->wait_us[k], rc);
        }
        if (env->delay_us > 0 && !last) usleep((useconds_t)env->delay_us);
    }
    // Retry the original request once if no accepted strip carried Nickel's marker.
    if (!m_ok) env->real_ioctl(fd, plat->send, (void *)orig);
    *env->ephemeral_marker += (uint32_t)N;
}
