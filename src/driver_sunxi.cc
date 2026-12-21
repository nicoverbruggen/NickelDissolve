// AllWinner (sunxi) e-ink driver. See driver_sunxi.h for why this is a separate file.

#include <cstdint>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include "driver_sunxi.h"
#include "util.h"

// ---- the update argument -----------------------------------------------------------------
// ioctl(fd, 0x406, ulong ubuffer[8]). Decoded on a Kobo Elipsa (fw 4.38.23697) against its
// 1404x1872 panel, cross-checked with the libkobo disassembly of Disp::flush, whose stores cover
// exactly r7+0x40..0x5c:
//
//   ubuffer[0] -> QRect with inclusive left, top, right, bottom
//   ubuffer[1]  = layer count
//   ubuffer[2]  = flush mode (see below)
//   ubuffer[3] -> disp_layer_config2 array
//   ubuffer[4] -> word the frame id is returned in (starts as 0xffffffff)
//   ubuffer[5] -> rotation
//   ubuffer[6]  = final argument copied by disp2, passed through unchanged

// AllWinner flush modes, from the kernel's own help text. A bitmask, not an enum, with 0x400 marking
// the regional ("RECT") variants:
//     EINK_INIT_MODE 0x01   EINK_DU_MODE 0x02   EINK_GC16_MODE 0x04   EINK_GC16_LOCAL_MODE 0x84
//     EINK_DU_RECT_MODE 0x402   EINK_GC16_RECT_MODE 0x404   EINK_A2_RECT_MODE 0x410
//     EINK_GC16_LOCAL_RECT_MODE 0x484
//
// GC16 (0x04) is the full black-flash refresh. Reissuing a page turn's own update per band while it
// says GC16 gives one flash PER BAND: slow, and it looks broken. That is what the first Elipsa attempt
// did. The bands need a flashless regional mode instead, the same idea as def_strip_wf on hwtcon.
// 0x420 is the default because the device demonstrably uses it for status-bar redraws that never
// flash, so it is known-good on this panel rather than guessed from the bitmask.
#define SX_MODE_BAND_DEF 0x420u

// ---- read Nickel's arguments -------------------------------------------------------------
// A write to /dev/null can succeed without reading a byte. Ask the kernel to copy the data
// into our own buffers instead. Use the syscall directly to avoid requiring a newer libc.
static bool nds_sunxi_copy(void *dst, const void *src, size_t size) {
    if (!src) return false;
    struct iovec local = { dst, size }, remote = { (void *)src, size };
    const int saved_errno = errno;
    const long n = syscall(SYS_process_vm_readv, getpid(), &local, 1UL, &remote, 1UL, 0UL);
    errno = saved_errno;
    return n == (long)size;
}

static bool nds_sunxi_read_update(const void *argp, struct nds_sunxi_update *update) {
    if (!nds_sunxi_copy(update->args, argp, sizeof(update->args))) return false;
    const uintptr_t addr = update->args[0];
    if (addr < 0x10000u || (addr & 3u)) return false;
    if (!nds_sunxi_copy(&update->rect, (const void *)addr, sizeof(update->rect))) return false;

    const auto &r = update->rect;
    // The sweep uses exclusive right and bottom edges. Keep the arithmetic in range.
    if (r.left < 0 || r.top < 0 || r.right < r.left || r.bottom < r.top ||
        r.right == INT32_MAX || r.bottom == INT32_MAX) return false;
    update->width  = r.right - r.left + 1;
    update->height = r.bottom - r.top + 1;
    return true;
}

bool nds_sunxi_read_page(const void *argp, struct nds_sunxi_update *page) {
    return nds_sunxi_read_update(argp, page) && page->width >= 512 && page->height >= 512;
}

// ---- discovery logging -------------------------------------------------------------------
void nds_sunxi_probe(unsigned long request, const void *argp, int turn_pending) {
    static int upd = 0, wait = 0;
    if (!argp) return;

    if (request == NDS_SUNXI_WAIT) {
        uint32_t frame;
        if (wait >= 40 || !nds_sunxi_copy(&frame, argp, sizeof(frame))) return;
        wait++;
        NDS_LOG("sunxi WAIT frame=%u", frame);
        return;
    }
    if (request != NDS_SUNXI_UPDATE || upd >= 200) return;
    struct nds_sunxi_update update;
    if (!nds_sunxi_read_update(argp, &update)) return;
    upd++;

    const uint32_t *u = update.args;
    if (upd <= 2)
        NDS_LOG("sunxi UPDATE #%d ubuffer = %08x %08x %08x %08x %08x %08x %08x", upd,
                u[0], u[1], u[2], u[3], u[4], u[5], u[6]);

    const auto &r = update.rect;
    NDS_LOG("sunxi UPD #%d rect=(%d,%d)-(%d,%d) %dx%d mode=0x%x turn=%d",
            upd, r.left, r.top, r.right, r.bottom, update.width, update.height, u[2], turn_pending);
}

// ---- the sweep ---------------------------------------------------------------------------

// Band boundary k of N across [l, l+W). Snapped down to an 8-pixel boundary because e-ink controllers
// commonly want an update region's x and width aligned, and a plain W/N split does not give that at
// every band count. The first and last edges stay exact so the sweep always covers the whole rect.
static int32_t nds_band_edge(int32_t l, int32_t W, int k, int N) {
    if (k <= 0) return l;
    if (k >= N)  return l + W;
    return l + ((int32_t)(((int64_t)W * (int64_t)k) / N) & ~(int32_t)7);
}

bool nds_sunxi_sweep(int fd, void *argp, const struct nds_sunxi_env *env, int *out_rc) {
    if (!env || !env->real_ioctl || !out_rc) return false;
    const int32_t l = env->page.rect.left, W = env->page.width;
    const int N = env->bands < 2 ? 2 : (env->bands > 32 ? 32 : env->bands);
    const uint32_t band_mode = env->band_mode ? env->band_mode : SX_MODE_BAND_DEF;

    // Change only our copies. Keep Nickel's layer, frame id and rotation pointers so the
    // driver reads the original layers and writes the frame id back to Nickel as usual.
    struct nds_sunxi_update band = env->page;
    band.args[0] = (uint32_t)(uintptr_t)&band.rect;
    band.args[2] = band_mode;

    int rc = -1;
    bool any = false;
    for (int k = 0; k < N; k++) {
        const int col = env->rtl ? (N - 1 - k) : k;
        const int32_t left  = nds_band_edge(l, W, col, N);
        const int32_t right = nds_band_edge(l, W, col + 1, N) - 1;
        if (right < left) continue;                       // a band the alignment collapsed to nothing

        band.rect.left = left;
        band.rect.right = right;
        rc = env->real_ioctl(fd, NDS_SUNXI_UPDATE, band.args);
        if (rc >= 0) {
            any = true;
            // The update ioctl RETURNS the frame id (the ids climb by exactly one per band), so each
            // band can be waited on by its own id. Without this the driver drops bands: the first
            // attempt submitted them back to back and only some reached the panel.
            uint32_t frame[NDS_SUNXI_WORDS] = { (uint32_t)rc };
            env->real_ioctl(fd, NDS_SUNXI_WAIT, frame);
        }
        if (env->delay_us > 0 && k != N - 1) usleep((useconds_t)env->delay_us);
    }

    if (!any) {                                           // every band refused: draw the page normally
        NDS_LOG("sunxi sweep: all %d bands failed, falling back to the original update", N);
        *out_rc = env->real_ioctl(fd, NDS_SUNXI_UPDATE, argp);
        return true;
    }
    if (nds_verbose_enabled)
        NDS_LOG("sunxi sweep: %d bands over %dx%d %s, first=[%d..%d] last=[%d..%d], "
                "mode 0x%x->0x%x, delay=%dus, last frame=%d",
                N, (int)W, (int)env->page.height, env->rtl ? "R->L" : "L->R",
                (int)nds_band_edge(l, W, 0, N), (int)(nds_band_edge(l, W, 1, N) - 1),
                (int)nds_band_edge(l, W, N - 1, N), (int)(nds_band_edge(l, W, N, N) - 1),
                env->page.args[2], band_mode, env->delay_us, rc);
    *out_rc = rc;
    return true;
}

