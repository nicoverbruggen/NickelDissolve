# NickelDissolve technical guide

NickelDissolve gives page turns a stepped wipe. It asks Kobo's display driver to update one vertical strip at a time using the page Nickel has already drawn. It does not render intermediate pages or install a kernel driver.

See the [README](README.md) for installation, removal and official device support. See [CONTRIBUTING.md](CONTRIBUTING.md) for the build and test procedure.

## How it works

The [core](src/nickeldissolve.cc) registers four optional hooks with NickelHook. Two intercept `ReadingView::goToNextPage` and `ReadingView::goToPrevPage` in `libnickel`. A third intercepts `ioctl` in `libkobo`. The fourth adds a control to [Reading settings](src/settingsui.cc) when the required widgets are available.

1. A next or previous page call marks a turn as pending, before Nickel handles it. The call determines the direction even if the reader has remapped the tap zones. A second call replaces the pending turn.
2. In sweep mode the first request on an enabled interface with **both width and height at least 512 pixels** consumes the pending turn. The time limit is about two seconds. Smaller requests pass through. This size check happens before the gesture and waveform checks. The mod does not check for a screen-sized rectangle, a zero origin or a successful change of page.
3. The gesture setting and the checks below decide whether to animate that rectangle. A rejected candidate can use up the turn. A page may arrive in several rectangles, so only part of it may animate. An unrelated large redraw during the same window can also qualify.
4. The driver divides the rectangle along its x axis. Each strip keeps the original top and height. Forward turns start at the right by default, previous turns at the left. The code works in update coordinates and does not compensate for rotation or infer the book's reading order.

### Per-gesture control

The [Qt event filter](src/gesture.cc) observes input without consuming it. A key press counts as a button. A touch or mouse release more than 40 screen pixels from the press counts as a swipe. A shorter move or exactly 40 pixels counts as a tap. When there is no recent classification, the mod uses the swipe setting. The last event can belong to a different action.

### Which requests animate

A **rectangle** specifies where to update. The **update mode** and **waveform** are separate choices. On the i.MX6SLL EPDC, full mode drives every pixel in the rectangle and partial mode drives changed pixels. Either can cover the whole screen. A waveform controls how the display drives a transition over time. The name in a trace describes a request. The driver can remap it, and its visible effect depends on the panel, waveform file, temperature and previous image.

| Interface | Default candidate | What each strip requests |
|---|---|---|
| [MediaTek HWTCON](src/driver_hwtcon.cc) | `GL16` (3), `GLR16` (4) or `GLKW16` (9), in either mode | Partial mode. On a colour display use GLR16 (4) for input 3 or 4, and GLKW16 (9) for input 9. Otherwise keep the input waveform. |
| [NXP MXCFB](src/driver_mxcfb.cc), 72 bytes | Partial mode with ID 5, 6, 7 or 10 | Partial mode with the input waveform. |
| [Allwinner sunxi](src/driver_sunxi.cc) | `DISP_EINK_UPDATE2` with the exact mode word `0x80440` (light) or `0x494` (dark) | Replace the packed mode word with `0x420` (GL16 plus the regional bit). |

HWTCON and MXCFB use integer division for the strip width. The rightmost strip takes the remainder even when sent first. Allwinner uses inclusive endpoints and rounds interior boundaries down to multiples of eight pixels relative to the left edge. The mod leaves the outer edges in place.

### Light, dark and colour pages

After v0.7, we changed the light-mode waveform for the Libra Colour and Clara Colour as part of the work on v1.0. For the measurements and findings, see [GLR16.md](GLR16.md).

These IDs belong to the **driver interface**. Using a number from the wrong column can request a different waveform.

| Raw ID | HWTCON (Libra Colour header) | MXCFB (Libra 2 driver) |
|---|---|---|
| 0 | INIT | INIT |
| 1 | DU | DU |
| 2 | GC16 | GC16 |
| 3 | GL16 | GC4 |
| 4 | GLR16 (also called REAGL) | A2 |
| 5 | No entry | GL16 |
| 6 | A2 | GLR16 (logged as REAGL) |
| 7 | No entry | GLD16 (logged as REAGLD) |
| 8 | GCK16 | DU4 |
| 9 | GLKW16 | GCK16 |
| 10 | GCC16 | GLKW16 |
| 11 | GLRC16 | No entry |
| 257 | AUTO | AUTO |

The mod asks `Device::getCurrentDevice()->hasColorDisplay()` to choose the HWTCON strip waveform. If the query is unavailable, it keeps the original waveform. It infers a dark turn from the incoming ID 9. It does not read the theme setting. An incoming GCK16 (8) passes through. Versions 0.6 and 0.7 requested 8 for light strips on colour panels. Their guides incorrectly called it GLKW16. Both Kobo’s driver and libkobo call 8 GCK16 and 9 GLKW16.

Kaleido uses a colour filter array (CFA). The mod does not inspect pixels. It skips HWTCON requests for GCC16 and GLRC16 by default and adds `HWTCON_FLAG_CFA_SKIP` to swept HWTCON strips. This asks the driver to skip colour processing. The flag is set even if the panel query returns mono.

This filter can miss colour. In firmware 4.46.23852, one `KoboScreenMTK::handleAutoWfm` path uses a sampled grey test to select 4 or 11 in light mode. The dark branch can select 9 without testing the pixels. Another path chooses 2 or 8 for grey and 10 for colour. Small marks can escape sampling. One page can also have separate text and image updates. If colours look wrong, disable the animation and compare the same page.

### HWTCON night mode and the first strip

The [Libra Colour driver](#public-sources) starts with waveform-based night mode enabled. It translates the requested ID before it submits the task. While this feature is enabled, translated IDs 8 and 9 select night mode and other IDs clear it. This path leaves framebuffer inversion off. An explicit `HWTCON_SET_NIGHTMODE` command disables waveform-based selection and controls inversion separately. The old light strip request (8) could select driver night mode even on a light page. The new request (4) keeps the usual light text waveform.

When night mode or the temperature zone changes, the driver waits for active waveform lookup tables (LUTs) to become free before it reassigns slots. The waveform file also matters. Both the `0x16` and `0x72` tables map 4 to slot 4. The `0x16` table maps both 8 and 9 to slot 2. The `0x72` table gives them separate slots 8 and 9.

A change from an ordinary update to the first colour-panel strip can trigger this wait if the translated ID changes the night state. Repeated strips in the same state do not require a change. To see whether this explains a pause, compare the effective waveform, night state, temperature zone, slot wait and power-up timing on the reader. A log of requested IDs alone cannot establish the cause.

### Scheduled refreshes

Nickel decides when to request a cleaning refresh. The reader's counter, chapter changes and content can affect this decision. The mod does not run its own page counter or send a cleaning refresh after each sweep.

On HWTCON, input IDs 2 and 8 pass through even with the experimental waveform filter disabled. On MXCFB, ID 2 and all full-mode requests pass through. When the reading view is open and such a request arrives without a pending turn, the mod also skips the next large non-flash update from the same gesture within about two seconds. These checks cover specific requests. They cannot identify every refresh that looks like a flash.

On the original Elipsa and Sage, Allwinner packs the waveform and flags into one word. The light reading mode combines GLR16 (`0x40`), regional (`0x400`) and REGAL (`0x80000`). The expected dark mode combines GLK16 (`0x94`) and regional. The mod passes every other word through unchanged, including GC16 (`0x4` or `0x80000004`), GCK16 (`0x80000090`), AUTO and requests with extra flags. A large cleaning refresh consumes the pending turn. Allwinner has no separate check for an unarmed flash.

## Pacing, waits and failures

| Interface | Default after a successful strip | Extra delay before the next strip |
|---|---|---|
| HWTCON | Wait for submission | 0 |
| MXCFB | No wait | 30,000 µs |
| Allwinner | Request frame sync by frame ID | 0 |

HWTCON and MXCFB let the caller choose a marker. Earlier strips get temporary markers from a counter starting at `0xF0000000`. The last strip in submission order carries Nickel's original marker. This preserves the ID for any later wait by Nickel. It does not make that marker cover every earlier strip. The mod does not reserve a marker range with the driver.

On the verified MediaTek path in `libkobo.so`, Nickel waits for submission after it sends a single tracked rectangle. The mod leaves the last strip's submission wait to Nickel in this case. Waiting twice can block Nickel until the driver finishes the update. If Nickel does not make a successful submission wait on the same file descriptor and marker, the mod waits before returning from `doBlit`. This check runs even when logging is off.

The mod checks the loaded code and the send site. It keeps its own wait for unknown implementations, override or nested calls, batches with multiple rectangles, untracked rectangles and marker zero. Earlier strips and explicit completion waits are unchanged.

The mod makes a working copy of the update description. It does not make a private copy of the framebuffer. The underlying driver can combine requests, read pixels later or retry regions after a collision. A short send or wait does not tell you when the framebuffer was last read or when the panel settled.

- HWTCON can wait for power during pipeline processing. It can signal submission before it selects a waveform slot, checks power again and triggers the controller. A missing marker or a timed-out wait can return zero. The Libra Colour source uses a 20-second marker timeout despite the five-second comment in the ioctl header. This limit applies to one wait. It tells us little about the duration of a typical strip.
- The Libra 2 MXCFB driver can merge adjacent rectangles. A completion wait for a missing nonzero marker can return zero. A successful wait can return a positive value. The delay between strips does not establish completion.
- Allwinner returns a frame order on its queued update path. A zero return alone does not establish that it queued a frame. The frame-sync wait can return without finding the order it was given.

If an HWTCON or MXCFB strip send returns an error, the mod logs the failure and continues. If no successful send carried Nickel's marker, it tries the original request once. A failed earlier strip can leave a gap even when the last strip succeeds. The hook reports success to Nickel after a sweep even if the retry failed. A wait error alone does not trigger a retry.

On Allwinner, the mod treats any nonnegative send result as a frame ID for the wait, including zero. The driver can reject zero. If all sends return errors, the mod retries the original request. Otherwise it returns the last send result even if the last strip failed. A partial failure can leave an incomplete page.

An idle display can take extra time to start. Power-up is one possible explanation for a pause on the first strip. The mod measures the gap since the last recognised HWTCON or MXCFB send, or the end of the last sweep. It does not read the power state. The idle settings below are experiments. A submission wait cannot guarantee that power-up is complete.

## Configuration reference

The mod reads `.adds/nickel-dissolve/config` once at startup. No file is required. Put one `key:value` on each line. Keys are case-sensitive, the first occurrence wins, and `#` starts a comment. Unknown keys have no effect. Use decimal integers. Reboot after editing the file. Delete it and reboot to restore the defaults.

| Key | Default | Effect |
|---|---|---|
| `nds_mode` | `sweep` | `sweep` enables animation. `observe` traces requests without sweeping. `off` disables the sweep and starts without verbose tracing. Startup logging and the settings hook remain. Other values select `sweep`. |
| `nds_strips` | Automatic | Set 2 to 32 strips. More strips add work and may slow the turn. |
| `nds_delay_us` | See pacing table | Extra delay between strips in microseconds, from 0 to 50000. |
| `nds_direction` | `rtl` | Use `ltr` to start forward turns on the left. Previous turns reverse the configured order. |
| `nds_animate_on_swipe` | 1 | Set to 0 to skip swipes and unclassified turns. |
| `nds_animate_on_tap` | 1 | Set to 0 to skip taps. |
| `nds_animate_on_button` | 1 | Set to 0 to skip button turns. |
| `nds_log` | 0 | Set to 1 to trace a sweep. |
| `nds_cold_skip_ms` | 0 | On HWTCON and MXCFB, skip the sweep after an idle gap of at least this many milliseconds. Zero disables it. |
| `nds_prewarm_ms` | 0 | On HWTCON and MXCFB, send a two-pixel strip at the leading edge after this idle gap in milliseconds. HWTCON also waits for its submission. Any positive value disables `nds_cold_skip_ms`. |

The Reading settings switch changes the running on/off flag and tries to save `nds_mode:sweep` or `nds_mode:off`. It copies the other settings and comments to a temporary file in the same folder and appends the new mode. If reading or saving fails, the mod keeps the original file and logs the error. In `observe` the switch can appear checked even though no animation runs. If you started in `observe`, reboot after saving the mode to resume animation.

### Per-device defaults

The mod estimates screen density from the diagonal pixel count and physical size reported by Qt. It accepts 100 to 400 dpi. For HWTCON and MXCFB it estimates portrait width as three quarters of the longest update edge seen so far. The target strip width is 0.354 inches. Allwinner uses the current rectangle width and a target of 0.687 inches. Without a usable density the fallback is 105 pixels per strip, or 203 on Allwinner.

The automatic count rounds to the nearest strip and stays between 2 and 12. It defaults to 10 before a usable width is available. For example, at 300 dpi a longest edge of 1448 pixels gives 10 strips, and 1680 gives 12. On Allwinner, 1404 pixels at 227 dpi gives 9 and 1440 at 300 dpi gives 7. These are calculated examples. An explicit `nds_strips` overrides the calculation.

### Debug settings

| Key | Default | Effect |
|---|---|---|
| `nds_debug_strip_waveform` | 0 | Use the defaults above. A positive decimal value overrides the strip waveform or Allwinner mode word. It also overrides dark turns. Remove it after testing and reboot. Use `1056` for `0x420`. The parser reads `0x420` as zero. |
| `nds_debug_wait` | `submission` | `complete` asks for a completion wait after each successful HWTCON or MXCFB strip, including the last. MXCFB has no submission wait. Allwinner ignores this option. |
| `nds_debug_cfa_skip` | 1 | Add `0x8000` to HWTCON strip flags. Setting 0 leaves any existing flag in place. |
| `nds_debug_force_bw` | 0 | Add the CFA skip flag to every intercepted HWTCON send, including menus and covers. **Applies in observe mode too.** Off mode disables this override. Leave this off for a stock trace. |
| `nds_debug_sweep_any_waveform` | 0 | Bypass the HWTCON and MXCFB waveform lists. The flash, geometry and release checks still apply. This can animate colour content. |

### Logs and testing

Read `.adds/nickel-dissolve/nickel-dissolve.log`. Startup diagnostics include firmware and hardware data when available. They do not determine the driver. The logger checks on its first write and tries to rotate an existing file larger than 256 KiB to `nickel-dissolve.log.old`. It can grow past that size during a run.

The trace is limited. For example, it records up to 96 distinct request numbers and 160 decoded framebuffer ioctl lines. Swept requests return before the ordinary passthrough trace. Strip sends use the underlying ioctl directly. Failed HWTCON and MXCFB strip sends log the driver, strip number in submission order, marker, waveform ID and `errno` even with verbose tracing off. See [Logs and debugging](CONTRIBUTING.md#logs-and-debugging) for HWTCON wait timing. Some config syntax errors enable tracing in sweep mode. Unknown keys and invalid values need not produce a warning.

For a comparison, start with `nds_mode:observe` and no debug overrides. Then repeat in `sweep` with `nds_log:1`. Reboot between runs and copy each log before the next run. Check forward and previous turns, tap zones, buttons, both orientations, light and dark pages, coloured illustrations and a scheduled refresh. Compare immediate turns with turns after the same idle interval.

VirtualNickel can check hooks, settings and request handling when the relevant calls are present. A trace measures software timing. Use the same physical reader and firmware with a camera to compare visible strip order, pauses, flashing, missing areas, residual images and colour. Check the first and last strips separately.

## Kobo hardware map

These are firmware package families and board identifiers. The first group uses 4.38.23852 (`kobo3` through `kobo11`), the second uses 4.46.23852 (`kobo12` through `kobo14`). They describe available boot images and the expected display path. They do not establish which kernel, panel revision or waveform file an individual reader uses.

| Package | Model | Platform and board identifiers | Release behaviour |
|---|---|---|---|
| `kobo3` | Touch (early) | `freescale` and `mx50-ntx` paths, including E60610 | Legacy MXCFB, trace only |
| `kobo4` | Touch, Glo, Mini, Aura HD | MX50, E60610D, E606B0, E50610, E606C0 | Legacy MXCFB, trace only |
| `kobo5` | Aura, Aura H2O | MX50, E606F0B, E606G0 | Legacy MXCFB, trace only |
| `kobo6` | Glo HD, Touch 2.0, Aura ONE, Aura Edition 2 v1, Aura H2O Edition 2 v1 | MX6SL, E60Q90, E70Q00, E60QL0, E60QM0A/B | Legacy MXCFB, trace only |
| `kobo7` | Clara HD, Aura Edition 2 v2, Aura H2O Edition 2 v2, Libra H2O, Forma, Nia | MX6SLL, E60K00, E60QL0, E60QM0, E70K00, E80K00. Nia uses MX6ULL, E60U20 | MXCFB, best effort |
| `kobo8` | Original Elipsa, Sage | B300, EA0P10 A, E80P00 A/C/D | Allwinner, best effort |
| `kobo9` | Libra 2 | MX6SLL, E70K10 | MXCFB, best effort |
| `kobo10` | Clara 2E | MX6SLL, E60K20 | MXCFB, best effort |
| `kobo11` | Elipsa 2E | MT8113T, EA0T00 A | HWTCON, supported |
| `kobo12` | Clara BW, Clara Colour | MT8113T, E60T00 D/E, CFA OFF or ON | HWTCON, supported |
| `kobo13` | Libra Colour | MT8113T, E70T00 A/C | HWTCON, supported |
| `kobo14` | Clara BW (TPV) | MT8113T, E60V00 D, OFF | HWTCON, supported model, different kernel |

The Clara BW and Clara Colour share a package on `kobo12`. Its kernel payload also appears in `kobo13`. The TPV Clara BW has its own payload. The Libra 2 package has one E70K10 kernel and several device trees. Board names alone do not identify the fitted power controller or explain differences in page turns.

The mod selects its code by the observed request number. The officially supported Clara BW, Clara Colour, Libra Colour and Elipsa 2E share the HWTCON display interface. The Reading settings row shows a plain switch for HWTCON. It adds a caution for the 72-byte MXCFB and Allwinner interfaces. A legacy or undetected interface can show as unsupported. A missing hook can affect one direction or feature independently. The row does not certify that the animation works on this reader.

### Update interfaces

| Interface | Send request | Wait requests used by the mod | Release |
|---|---|---|---|
| HWTCON | `0x4024462e` (36 bytes) | Submission `0x40044637`, completion `0xc008462f` | Can sweep |
| MXCFB | `0x4048462e` (72 bytes) | Completion `0xc008462f` if configured | Can sweep |
| MXCFB legacy | `0x4044462e` (68 bytes) or `0x4040462e` (64 bytes) | Recognises `0x4004462f` | Trace only |
| Allwinner disp2 | `0x406` | Frame sync `0x4014` | Can sweep |

The [shared offsets](src/driver_common.h) for HWTCON and MXCFB are top, left, width, height, waveform, mode and marker at bytes 0, 4, 8, 12, 16, 20 and 24. HWTCON puts flags at 28 and dither at 32. The 72-byte MXCFB request puts temperature at 28, flags at 32, dither at 36 and quantisation at 40. The mod does not decode MXCFB dither, so zero in that trace is a placeholder. The same request number can have another meaning on another interface. On Libra 2, `0x40044637` sets the temperature update period.

An encoded size does not prove what the kernel copies. For example, the Aura and Aura H2O sources use the size of the 68-byte structure in the handler for the 64-byte command. The 4.38.23852 legacy Nickel path uses the 68-byte command. Do not infer a 64-byte-only device from an isolated constant.

Allwinner uses `/dev/disp`. Nickel supplies eight 32-bit words. The driver reads the first seven for both update and wait commands. On update, word 0 points to the inclusive rectangle, word 1 is the layer count, word 2 holds the mode and flags, word 3 points to the layers, word 4 points to the result and word 5 points to rotation. The driver also reads word 6. The mod copies the seven words and the rectangle, with or without verbose logging. If the copy fails, it passes the update through. For each strip it changes its own copy and keeps Nickel's layer, result and rotation pointers. The mod uses the ioctl return value for each strip's wait. Nickel reads the pointed result. The driver can leave that result unchanged on a zero return.

## Build

Run `./build.sh` to create `KoboRoot.tgz` for Kobo 4.x. The [symbol checker](test/syms/main.go) covers a list of individual builds. Symbol presence alone cannot establish a minimum working firmware version or verify a display driver.

Use `./build.sh clean all strip koboroot NDS_PRERELEASE=1` for the diagnostic build. It enables tracing unless the mod is off and allows legacy MXCFB candidates. By default those still need a pending turn, a large rectangle, partial mode and waveform 6 or 7. A matching number does not prove the device supports the intended waveform. Use observe mode to collect evidence first.

## Firmware and driver references

For the package map, compare the kernel files under `upgrade/` with `KoboRoot.tgz` members `./etc/init.d/rcS` lines 3–16 and 87–112, `./bin/kobo_config.sh` lines 10–18 and 46–75, and `./etc/init.d/upgrade-wifi.sh` lines 35–80. An empty upgrade directory or an entry in a shared library is insufficient.

The following addresses are hexadecimal virtual addresses in the named 4.x binaries under `KoboRoot.tgz/./usr/local/Kobo/`. The mod looks up symbols independently of these addresses.

| Build and file | What to check |
|---|---|
| 4.46.23852 `libnickel.so.1.0.0` | Hybrid text and image regions at `0xf9fc78–0xfa01ac`, refresh decisions at `0xfa05b8–0xfa07d2`. |
| 4.46.23852 `platforms/libkobo.so` | `KoboScreenMTK::handleAutoWfm` at `0x262f0–0x265a4`. The dark branch stores 9 at `0x26322–0x26324`. The grey check at `0x2658a` selects 4 or 11. |
| 4.46.23852 `platforms/libkobo.so` | The tracked MediaTek path can wait for the preceding marker's completion at `0x27300–0x27320` before sending at `0x26f18`. After a successful send, the test at `0x26f54` excludes rectangles with Qt flag `0x800000`. The loop at `0x27ed6–0x27f02` visits tracked markers and calls `cmdIoctl` for submission at `0x2803e`. The override path at `0x26d74–0x26dae` can ask about a projected marker before sending the batch. |
| 4.38.23852 `platforms/libkobo.so` | MediaTek completion waits at `0x210a4–0x210c6` and `0x220c4–0x220ec`. NXP sends at `0x16980` and `0x17c98`, waveform choices at `0x17f98–0x17ff2`. Allwinner mode packing at `0x1beb8–0x1bf96`, `Disp::flush` at `0x1ab1c–0x1abae`, frame wait at `0x1a574`. |

### Checking the Libra Colour waveform IDs

In [Kobo’s 4.46.23852 download](https://ereaderfiles.kobo.com/firmwares/kobo13/Oct2026/kobo-update-4.46.23852.zip), both `upgrade/mt8113t-ntx/E70T00-A0x00/boot.img` and `E70T00-C0x00/boot.img` contain the same Linux 4.9.77 kernel. These addresses apply to that kernel.

- `hwtcon_core_get_wf_mode_name` at `0xc04dd6c8` looks up 4, 8 and 9 as `glr16`, `gck16` and `glkw16`. Follow the branches to the string pointers at `0xc0d34a5c`, `0xc0d34a68` and `0xc0d34a6c`. Compare `KoboScreenMTK::idToWaveform` at `0x2570c` in the same package’s `platforms/libkobo.so`.
- The send handler calls `wf_lut_wfmode_user2driver` at `0xc04d7704`. The driver checks the translated ID for night mode at `0xc04df110–0xc04df140`. Its REAGL check at `0xc04dccb8` accepts 4, 9 and 11. It excludes 8.
- `wf_lut_parse_wf_file` selects the `0x16` table at `0xc09696bc` or the `0x72` table at `0xc0969644` for the corresponding waveform file version. The firmware package alone cannot tell you which waveform file a given panel uses.

### Public sources

Kobo publishes compressed source archives. For a split archive join the parts in filename order before extracting it. The paths and line numbers below refer to files inside the named archive. These are driver sources. They can differ from the code in a shipped kernel.

- [Libra Colour](https://github.com/kobolabs/Kobo-Reader/tree/7a762964e7fa71ad8e8df50dd1b6eee721a43217/hw/mt8113-libraC_vision7), `kernel.tar.zst.part-aa` and `part-ab`. Under `linux/v4.9/`, see `include/linux/hwtcon_ioctl_cmd.h` lines 38, 61–76, 118–142 and 180–197 for CFA, IDs, layout and commands. Under `drivers/misc/mediatek/hwtcon/`, see `hwtcon_fb.c` lines 388–437 and 527–575 for remapping and ignored requests.
  - Night mode and slots in the same driver directory are in `hwtcon_fb.c` lines 745–755, 802–812 and 1571–1576, `hwtcon_core.c` lines 637–642, 887–910, 1838–1895 and 2722–2756, and `hal/hwtcon_wf_lut_config.c` lines 102–190 and 833–869.
  - For the driver's timing records, see `hwtcon_core.c` lines 327–391. The interval labelled `trigger_pipeline` includes a conditional power wait and the pipeline update at lines 1897–1958. The separate `wait_power_good` interval covers the later check at lines 2238–2241. In the 4.46.23852 `kobo13` kernel, the power check at `0xc04df68c` can lead to a wait at `0xc04df93c` or `0xc04dfbe4` before the pipeline call at `0xc04df6a0`.
  - See `hwtcon_def.h` line 129 for the timeout and `hwtcon_core.c` lines 731–743, 761–862, 2115–2142, 2230–2250 and 2284–2312 for idle power, waits, submission, trigger and CFA. In the 4.46.23852 `kobo13` kernel, compare submission at `0xc04df980` with slot selection at `0xc04df9b4`, power at `0xc04df9d0` and trigger at `0xc04dfa3c`.
- [Elipsa 2E](https://github.com/kobolabs/Kobo-Reader/tree/7a762964e7fa71ad8e8df50dd1b6eee721a43217/hw/mt8113-elipsa2e), `kernel.tar.bz2.partaa` and `partab`. See `kernel/linux/v4.9/include/linux/hwtcon_ioctl_cmd.h` lines 41–55, 103–120 and 159–175. Its waveform list omits the Libra Colour header's IDs 10 and 11.
- [Libra 2](https://github.com/kobolabs/Kobo-Reader/tree/7a762964e7fa71ad8e8df50dd1b6eee721a43217/hw/imx6sll-libra2), `kernel.tar.bz2`. See `kernel/include/uapi/linux/mxcfb.h` lines 77–82, 96–101, 127–184 and 273–287. In `kernel/drivers/video/fbdev/mxc/mxc_epdc_v2_fb.c`, see lines 204–216 for IDs, 4331–4417 for merging, 5254–5307 and 7410–7510 for remapping, 5661–5729 for completion and 5837–5966 for request handling.
- [Aura](https://github.com/kobolabs/Kobo-Reader/tree/7a762964e7fa71ad8e8df50dd1b6eee721a43217/hw/imx507-aura), `linux-2.6.35.3.bz2`. Compare `include/linux/mxcfb.h` lines 93–126 and 166–168 with `drivers/video/mxc/mxc_epdc_fb.c` lines 3904–3936. In the [Aura H2O](https://github.com/kobolabs/Kobo-Reader/tree/7a762964e7fa71ad8e8df50dd1b6eee721a43217/hw/imx507-aurah2o) archive `linux-2.6.35.3.tar.bz2`, see `linux-2.6.35.3/drivers/video/mxc/mxc_epdc_fb.c` lines 4071–4082.
- [Elipsa](https://github.com/kobolabs/b300-elipsa/tree/36be98aa797ac833ce7c59e0dc70734dd5e99a3a), `elipsa.tar.bz2.part00` through `part43`. Under `linux-4.9/`, see `include/video/sunxi_display2.h` lines 906–919. Under `drivers/video/fbdev/sunxi/disp2/disp/`, see `dev_disp.c` lines 3072–3102, 3336–3392 and 3919–3934 for the seven-word read, update and wait, `de/include.h` lines 1396–1401 and 1464–1500 for geometry and GL16, `de/disp_eink.h` line 28 for the regional bit, and `de/disp_eink_manager.c` lines 3131–3157 for frame ID checks.
- [Sage](https://github.com/kobolabs/b300-sage/tree/892d4a319b2424fbd7db41f479e5373232030e7e), `sage.tar.bz2.part00` through `part43`. Under `linux-4.9/drivers/video/fbdev/sunxi/disp2/disp/`, see `dev_disp.c` lines 3191–3203, 3437–3493 and 4020–4035, `de/disp_eink.h` line 28 and `de/eink_pipeline_manager.c` lines 5002–5069. The 4.38.23852 Elipsa kernel's active-list search resembles this Sage source more closely than the published Elipsa implementation.

The [NXP i.MX 6SLL Applications Processor Reference Manual, Rev. 0, chapter 19, pages 753–758](https://datasheets.pl/elementy_czynne/IC/I/I-MX-6SLL.pdf#page=753) explains rectangle size, full and partial modes, collisions, working-buffer completion and concurrent updates. The [NXP i.MX Linux Reference Manual, L5.4.47_2.2.0, pages 170–172](https://community.nxp.com/pwmxy87654/attachments/pwmxy87654/imx-processors/167607/1/i.MX_Reference_Manual.pdf#page=170) describes the Linux update schemes, requests, markers and power-down delay. For the byte layout, use Kobo's header. The example on page 172 lists `left` before `top`. Kobo's Libra 2 header places `top` first. These NXP references apply to i.MX. The MediaTek details above come from Kobo's software.
