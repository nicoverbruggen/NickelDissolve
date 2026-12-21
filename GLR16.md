# GLR16 and ghosting on the Libra Colour

NickelDissolve uses GLR16 (4) with partial updates for light-mode text strips on the Libra Colour and Clara Colour. In a split-screen test on one Libra Colour, switching to full updates made no visible difference to the traces of text left on a white page.

## What changed after v0.7

[Issue #6](https://github.com/nicoverbruggen/NickelDissolve/issues/6) reported faster ghosting buildup over 20 to 30 pages with animation enabled. Two things changed between the stock turn in the report and the animated strips in v0.7.

| Request | Waveform | Update mode |
|---|---|---|
| Nickel's light text turn in the report | GLR16 (4) | Full |
| NickelDissolve v0.7 strips | GCK16 (8) | Partial |
| Revised light text strips | GLR16 (4) | Partial |

The v0.7 guide called ID 8 GLKW16. Kobo's [MediaTek driver and firmware](ABOUT.md#public-sources) identify it as GCK16, a dark-mode waveform. GLKW16 is ID 9 and remains the default for dark turns that request it. The tests below held the waveform at GLR16 to isolate the effect of update mode.

## What happens to a white pixel

The controller tracks the requested pixel state. A pixel can still show a faint trace of a letter even when the controller records it as white.

E Ink's [5-bit waveform specification, sections 2.2 and 2.3.5](https://files.waveshare.com/upload/c/c4/E-paper-mode-declaration.pdf#page=1) describes three states for white. State 30 is ordinary white. The REAGL image processing algorithm can select states 29 and 31 for special transitions to white.

On the tested reader, the GL16 and GLR16 tables were byte-for-byte identical across all 14 temperature ranges. The preprocessing step determines which transitions GLR16 uses. The table below counts frames with a nonzero drive code at 25 °C, temperature zone 8.

| Waveform | Transition | Frames with a nonzero drive code |
|---|---|---|
| GLR16 | Ordinary white to ordinary white (30 → 30) | 0 of 23 |
| GLR16 | Ordinary white to special white (30 → 29) | 22 of 23 |
| GLR16 | Ordinary white to special white (30 → 31) | 3 of 23 |
| GLR16 | Black to black (0 → 0) | 21 of 23 |
| GC16 | Ordinary white to ordinary white (30 → 30) | 26 of 29 |

The ordinary GLR16 white-to-white entry was zero in all 532 frames across the 14 ranges. A full update can run the waveform over the whole rectangle while leaving those pixels alone. A scheduled GC16 cleaning refresh can drive them.

## Tests on a physical reader

The reader was a Kobo Libra Colour (390) running firmware 4.46.23852 with panel `EC070KH2C1`. The driver used `/data/init_bin/wf_lut.gz` (SHA-256 `661c1602a740ce2426d54209044ed6da281ef766c3593cb0106e0222a039acd0`). The counts above come from decoding that file. We did not measure electrode voltages.

The [Libra Colour driver](ABOUT.md#public-sources) reads a big-endian offset and length for each temperature zone and waveform. See `hal/hwtcon_wf_lut_config.h` lines 36–45 and `hal/hwtcon_wf_lut_config.c` lines 656–724. For zone 8, mode 4 starts at `0xBDCC0` in the decompressed file.

We interpreted each 256-byte frame as a 32 × 32 table of two-bit drive codes. With that layout, the entry for 30 → 30 occupies bits 4 and 5 of byte 247, counting from zero.

### Repeating an unchanged strip

We sent the same 105 × 1680 strip eight times with GLR16, colour processing disabled and no dithering. We checked all 176,400 source pixels before and after each request. The first partial request ran the waveform. The previous panel state was uncontrolled, so we excluded that request from the comparison.

| Subsequent requests | Waveform starts | Time from send to completion |
|---|---|---|
| 3 partial | 0 | 13–16 ms |
| 4 full | 4 | 285–294 ms |

REAGL was active in both modes. The test waited for completion after each request. The animation normally waits for submission, so these times do not predict the duration of a sweep.

### Comparing residual text

1. Clear the screen to white with GC16 in full mode.
2. Draw identical text patterns on both halves. Return both halves to white with GLR16 in partial mode.
3. Keep the framebuffer white. Send GLR16 in partial mode on the left and full mode on the right.
4. Repeat from the clean screen with the sides reversed. Hold the final image for inspection.

After step 2, the controller's working buffer recorded 111,927 pixels in state 31 on each half. This shows that partial mode allowed special white transitions. After step 3, both halves reported ordinary white as the current state. On visual inspection, the two halves looked the same.

This test checked whether another update cleared existing traces. It did not measure ghosting buildup over 20 to 30 animated page turns. That comparison would need the same pages, starting refresh, lighting and cleaning schedule in both runs. We have no equivalent measurement on a Clara Colour.
