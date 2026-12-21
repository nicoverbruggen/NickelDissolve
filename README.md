# NickelDissolve

NickelDissolve adds a Kindle-style page-turn animation to Kobo's built-in reader. The new page appears in a series of vertical bands. See the [short demo on a Clara BW](https://www.youtube.com/shorts/viUPrkyF2Yg).

> [!IMPORTANT]
> This mod is for **Kobo firmware 4.x**. Official support covers the **Clara BW, Clara Colour, Libra Colour and Elipsa 2E**. Check [device support](#which-devices-work) before installing. Back up your Kobo first.

## What it does

Swipes, taps and page-turn buttons can all trigger the animation. By default, the next page sweeps from right to left and the previous page sweeps the other way. The direction follows Kobo's next or previous page command, even if you change the tap zones. You can turn the animation off for individual gestures.

Some turns still use Kobo's normal refresh. For example, a scheduled flash can replace the sweep, including on the original Elipsa and Sage. On colour readers, the mod uses the refresh type Kobo requests to decide whether to animate an area. Kobo can update text and pictures separately, so part of a page with colour content can still animate. In Dark Mode even the whole page can animate.

## Which devices work?

NickelDissolve targets Kobo's 4.x firmware with Qt 5. The minimum compatible 4.x version has not been established. Firmware and hardware revisions can affect the animation.

| Support in release builds | Kobo models |
|---|---|
| Official | Clara BW, Clara Colour, Libra Colour, Elipsa 2E |
| Best effort | Original Elipsa, Sage, Libra 2, Clara 2E, Clara HD, Forma, Nia, Libra H2O, Aura Edition 2 v2, Aura H2O Edition 2 v2 |
| No animation on the older display interfaces | Glo HD, Touch 2.0, Aura ONE, Aura Edition 2 v1, Aura H2O Edition 2 v1, Aura, Aura H2O, Touch, Glo, Mini, Aura HD |

The mod checks how Kobo updates the screen. The Reading settings show a plain switch on officially supported devices and a warning on best-effort devices. If the mod does not recognise the display interface, it skips the animation and can show **Unsupported**.

## Install

1. Download `KoboRoot.tgz` from the [release page](https://github.com/nicoverbruggen/NickelDissolve/releases). Keep the file compressed.
2. Connect your Kobo over USB. Copy the file into the hidden `.kobo` folder on the reader.
3. Safely eject the Kobo and let it finish updating and restarting.
4. Open a book and turn a few pages of text. Animation is on by default. An upgrade keeps your existing settings.

## Settings

Open **Settings → Reading → Page Appearance** and look for **Page turn animations**. In normal use the switch takes effect on the next turn. If the mod cannot save the change, it keeps your existing settings file and logs the error. The switch setting then lasts only until you restart. If the switch is missing, use the configuration file.

Connect over USB and open `KOBOeReader/.adds/nickel-dissolve/`. The `doc` file lists the settings. Edit the plain-text file `config` or create it without a file extension. Use one setting per line. Replace an existing line for the same key because the first value wins.

For example, to keep swipe and button animations but skip taps, add this line.

```text
nds_animate_on_tap:0
```

Set `nds_mode:off` to disable the animation or `nds_mode:sweep` to enable it. Delete only `config` to restore all defaults. After any manual edit, safely eject the Kobo and restart it.

## Reporting a problem

If a page looks wrong, turn off the animation and try the same turn again. If the problem only happens after a pause, note roughly how long you waited. Include the model, firmware, gesture, direction and whether Dark Mode was on in your [report](https://github.com/nicoverbruggen/NickelDissolve/issues).

For an animation problem, set `nds_mode:sweep` and `nds_log:1` in `config`, restart and reproduce it soon after startup. The mod limits some traces. For a comparison with animation disabled, remove any `nds_debug_*` overrides, set `nds_mode:observe` and restart. In this mode the switch can still look checked.

Save the relevant part of `KOBOeReader/.adds/nickel-dissolve/nickel-dissolve.log`, including the latest startup messages. Review it before sharing. Verbose logs can include touch coordinates and configuration details. If the file is missing, mention that in the report. Restore your previous settings and restart when you finish.

## Is it safe?

The mod runs inside Kobo's software. A failed display update can leave part of the old page visible, and a firmware change can cause a crash. If the reader restarts during startup, the mod's startup protection may prevent it from loading again. If problems continue and you can connect over USB, remove the mod.

## Remove

Save any settings or logs you want to keep. Delete `KOBOeReader/.adds/nickel-dissolve/uninstall`, safely eject and restart. When the plugin next loads, it removes itself, its configuration and its logs.

## Technical details

See [ABOUT.md](ABOUT.md) for the display drivers, defaults and advanced settings. See [CONTRIBUTING.md](CONTRIBUTING.md) to build the mod or contribute.

## Credits

Built on [NickelHook](https://github.com/pgaskin/NickelHook) by Patrick Gaskin. This mod was created by the author with the help of some large language models, including Anthropic's Opus and Fable. Tested on the author's own devices and some Kobos by members of the community. Thank you!
