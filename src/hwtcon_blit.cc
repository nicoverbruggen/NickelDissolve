// The SEND ioctl omits the Qt flag that decides whether Nickel waits.
// Keep that decision local to the verified KoboScreenMTK::doBlit call.
#include <QCryptographicHash>
#include <QRect>
#include <QVector>
#include <dlfcn.h>
#include "hwtcon_blit.h"
#include "util.h"

// NickelHook's PLT installer. Use it only after checking the private ABI and
// the existing slot. An unconditional hook could replace another mod's hook.
extern "C" __attribute__((visibility("hidden"))) void *nh_dlhook(void *, const char *, void *);

namespace {
struct BlitRect {
    quint64 flags;
    QRect rect;
};
static_assert(sizeof(BlitRect) == 24 && offsetof(BlitRect, rect) == 8, "Unexpected BlitRect ABI");
using Blit = void (*)(void *, const QVector<BlitRect> &, bool);
Blit original;
int (*driver_ioctl)(int, unsigned long, void *);
uintptr_t send_return;

struct Batch {
    bool eligible;
    int fd;
    uint32_t marker;
    unsigned long submission;
};
thread_local Batch *current;

void blit(void *screen, const QVector<BlitRect> &rects, bool ordinary) {
    Batch *outer = current;
    // A later rectangle can replace the same key in Nickel's marker map.
    // Bit 23 excludes the rectangle from the map altogether.
    Batch batch = { !outer && ordinary && rects.size() == 1 && !(rects.first().flags & 0x800000) };
    if (outer) outer->eligible = false;
    current = &batch;
    original(screen, rects, ordinary);
    current = outer;

    // Nickel rereads the shared marker after SEND. If it changed or the wait
    // failed, cover the actual last strip before returning to the caller.
    if (batch.marker) {
        const int saved = errno;
        uint32_t marker = batch.marker;
        const int rc = driver_ioctl(batch.fd, batch.submission, &marker);
        NDS_LOG("final-strip fallback WAIT_SUBMISSION marker=%u rc=%d", batch.marker, rc);
        errno = saved;
    }
}

// 4.46.23852 libkobo.so. Check the mapped code, including the PLT used by
// doBlit, getUpdateMarker, and the contiguous cmdIoctl and doBlit functions.
// An unknown build keeps the usual wait inside the sweep.
bool verified(const char *path, uintptr_t base) {
    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps) return false;
    bool code = false, writable = false;
    char line[512], perms[5], name[256];
    unsigned long lo, hi, offset;
    while (fgets(line, sizeof(line), maps)) {
        if (sscanf(line, "%lx-%lx %4s %lx %*s %*s %255s", &lo, &hi, perms, &offset, name) != 5 ||
            strcmp(name, path) || lo < base || lo - base != offset) continue;
        if (lo == base && hi - base >= 0x2839c && !strcmp(perms, "r-xp")) code = true;
        if (lo <= base + 0x4152c && hi >= base + 0x41a30 && !strcmp(perms, "rw-p")) writable = true;
    }
    fclose(maps);
    if (!code || !writable) return false;
    const char *image = reinterpret_cast<const char *>(base);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(image + 0x12900, 0x1698);
    hash.addData(image + 0x24d54, 0x14);
    hash.addData(image + 0x267a8, 0x530 + 0x16c4);
    return hash.result().toHex() == "994881bbdd866dc76a5dc697c0787141853dade9963e0db4f2f80efaa8e70288";
}

bool slot(uintptr_t base, uintptr_t offset, uintptr_t target) {
    const uintptr_t entry = *reinterpret_cast<const uintptr_t *>(base + offset);
    return entry == base + target || entry == base + 0x12900; // unresolved PLT
}
} // namespace

bool nds_blit_install(const char *library, int (*ioctl_fn)(int, unsigned long, void *)) {
    if (!ioctl_fn || sizeof(void *) != 4) return false;
    const char *symbol = "_ZN13KoboScreenMTK6doBlitERK7QVectorI8BlitRectEb";
    void *handle = dlopen(library, RTLD_NOLOAD | RTLD_NOW);
    if (!handle) return false;
    void *target = dlsym(handle, symbol);
    Dl_info info;
    bool installed = false;
    if (target && dladdr(target, &info)) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
        if (reinterpret_cast<uintptr_t>(target) == base + 0x26cd9 && verified(library, base) &&
            slot(base, 0x41920, 0x26cd9) && slot(base, 0x416e0, 0x267a9) && slot(base, 0x4152c, 0x24d55)) {
            original = reinterpret_cast<Blit>(target);
            driver_ioctl = ioctl_fn;
            send_return = base + 0x26f1c;
            installed = nh_dlhook(handle, symbol, reinterpret_cast<void *>(blit)) == target;
        }
    }
    dlclose(handle);
    return installed;
}

bool nds_blit_defer(uintptr_t caller, int fd, uint32_t marker, unsigned long submission) {
    if (!current || !current->eligible || (caller & ~uintptr_t(1)) != send_return || !marker)
        return false;
    *current = { false, fd, marker, submission };
    return true;
}

bool nds_blit_pending(int fd, unsigned long request, const void *arg) {
    return current && current->marker && current->fd == fd && current->submission == request &&
           arg && current->marker == nds_rd32(static_cast<const uint8_t *>(arg), 0);
}

void nds_blit_waited() {
    current->marker = 0;
}
