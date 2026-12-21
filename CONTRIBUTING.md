# Contributing to NickelDissolve

The [README](README.md) covers installation and use. [ABOUT.md](ABOUT.md) describes the display drivers, page-turn rules and configuration. The project follows the shared [NickelGuidance](https://github.com/nicoverbruggen/NickelGuidance) conventions where available.

## Building

Run the following from a shell with Git, Bash, Podman and a compatible `tar`. Start Podman first. The [build script](build.sh) calls `podman` directly and uses macOS tar options including `--no-mac-metadata`. On other hosts, check that your tar accepts those options or use the [CI build](.github/workflows/build.yml) in the NickelTC image.

```sh
git clone --recursive https://github.com/nicoverbruggen/NickelDissolve.git
cd NickelDissolve
./build.sh
```

For an existing checkout, run `git submodule update --init --recursive` to get the pinned NickelHook revision. No separate ARM toolchain or Qt installation is needed on the host.

By default the script runs `make clean all strip koboroot` in `ghcr.io/pgaskin/nickeltc:1.0`. Set `NICKELTC_IMAGE` to override the image. Arguments to `./build.sh` replace the default make targets. The script copies back `KoboRoot.tgz` and `src/libnickeldissolve.so` only if both exist in the container. Temporary archives go in `tmp/build/`.

For a private diagnostic build, run `./build.sh clean all strip koboroot NDS_PRERELEASE=1`. This relaxes the restriction on older i.MX display interfaces and enables tracing unless the mode is off. The gesture and refresh filters still apply. The output filenames are the same as for a release build. Do not publish this package.

The script runs `git describe --tags --always --dirty` on the host and passes the result to make. Builds can show a tag, a tag with a commit distance and hash, or a hash, with a possible `-dirty` suffix. Without a version the log uses `dev`. CI checks out the full history and runs make directly.

## Package and device checks

Run `tar -tvzf KoboRoot.tgz`. The default archive contains these four files.

| Path on the Kobo | Purpose |
|---|---|
| `/usr/local/Kobo/imageformats/libnickeldissolve.so` | ARM Qt 5 plugin |
| `/mnt/onboard/.adds/nickel-dissolve/doc` | Settings and troubleshooting guide |
| `/mnt/onboard/.adds/nickel-dissolve/mod.manifest` | NickelModManager metadata for the packaged library |
| `/mnt/onboard/.adds/nickel-dissolve/uninstall` | Keep this marker installed unless removing the mod. |

The build generates [the manifest](https://github.com/nicoverbruggen/NickelModManager/blob/develop/docs/mod-manifest.md) after stripping the library. Release builds use the release tag as the version. Check that the manifest's `sha256` matches the extracted library and that NickelModManager shows the expected version after a fresh install and an upgrade.

The archive includes no `config`. An upgrade leaves that file in place. Follow the [installation instructions](README.md#install). Use the same book, pages, firmware and display settings for a comparison.

1. Record the stock behaviour. Check forward and backward turns with taps, swipes and buttons where available. Include ordinary text, a scheduled flash, Dark Mode, a page with colour content where applicable, and a turn after a pause.
2. Repeat in `sweep` mode. Check direction, missed bands and how the page looks after the sweep. Kobo may refresh separate areas of the same page. A normal refresh on some turns is expected.
3. Check **Settings → Reading → Page Appearance**. Try the switch, turn a page, then restart and verify the saved mode. Also check the row with enlarged text. If absent, use `config` to change the mode.
4. Save any logs and settings you need. [Remove the mod](README.md#remove) and check ordinary turns after restarting.

A virtual reader can check startup, settings, file handling and the requests the mod makes. Check visible timing, colour, ghosting and behaviour after idle on a physical reader.

For settings changes, use a disposable `config` with comments, unrelated keys and duplicate `nds_mode` entries. Check that the switch leaves one mode entry and keeps the other settings and comments. Simulate a read or write failure and check that the original file stays byte-for-byte identical, the log reports `could not save nds_mode` and the switch still works for the current session.

### Startup and removal

NickelHook temporarily renames the library with a `.failsafe` suffix during startup. After successful initialisation it schedules restoration of the original name after three seconds. If Nickel exits before restoration, the plugin may stay disabled on the next launch. This mechanism does not run the uninstall routine.

Deleting `.adds/nickel-dissolve/uninstall` or creating `uninstall-now` in that folder requests removal when NickelHook next loads the plugin. The uninstall routine removes the mod's settings, guide, manifest, markers and logs, then tries to remove the empty folder. A `disabled-by-safety` file instead makes the display hook pass updates through. Check for its startup message if a recognised display stays inactive.

## Logs and debugging

Read `KOBOeReader/.adds/nickel-dissolve/nickel-dissolve.log` over USB. On a reader with shell access, `logread` can also show NickelHook messages. Review excerpts before sharing them. Logs can include board information, parsed configuration values and touch coordinates.

- Startup normally logs the mod version, firmware when available and selected settings, even in `off` mode. The Reading settings switch writes its own messages.
- In `sweep` mode, successful sweeps normally stay quiet. MediaTek and i.MX strip submission failures log the driver, strip number in submission order, marker, waveform ID and `errno`.
- For animation traces, use `nds_mode:sweep` and `nds_log:1`. For comparison without sweeps, use `nds_mode:observe`. Remove debug overrides first. In particular, `nds_debug_force_bw:1` can still change MediaTek updates in observe mode.
- Restart after editing `config` and reproduce the issue promptly. Some configuration errors detected at startup also enable verbose tracing. Unknown keys are ignored.
- In observe mode the Reading switch can appear checked. Turning it off and on saves `sweep`, but the cached observe setting still prevents animation until restart.

Look for `turn:`, `SWEEP`, `no-anim`, `SETTLE`, `COLD-SKIP` or `sunxi sweep` as applicable. The driver sends the bands directly, so the intercepted ioctl trace does not show every band. In MediaTek and i.MX `SWEEP` lines, `wf` identifies the incoming waveform and `band_wf` the requested override. A zero override reuses the incoming waveform. On MediaTek, 6 is `A2`, 8 is `GCK16` and 9 is `GLKW16`. On i.MX those numbers have different meanings.

On MediaTek, match a `final-strip` line to Nickel's `ioctl` wait by marker. A `deferred` line means the mod left submission to Nickel. Check for one successful `ioctl` submission wait for that marker. A `fallback` line means the matching wait was missing or failed. Check both directions and confirm that the next turn still passes through Nickel's completion wait when requested. With `nds_debug_wait:complete`, expect the mod's own completion wait even on the tracked path.

Verbose mode traces up to 40 final strip decisions and includes Nickel's waits in the first 160 logged display ioctls with magic `F`. Timed entries show submission or completion, the return code (`rc`) and `errno` on failure. `elapsed_us` measures time inside the wait ioctl in microseconds (-1 if unavailable). It does not measure when the panel visibly settles. The sweep time excludes any wait that Nickel issues after the mod returns from the send.

On MediaTek, each verbose `sweep timing` line lists `send/wait_us` pairs in submission order, starting at the leading edge. Each pair gives the time in microseconds inside the send and wait ioctls. A dash means the mod made no local wait for that band. Check for a deferred wait or a failed send. A value of `-1` means the timer was unavailable. The mod collects the samples in memory and writes them after the sweep.

Use `first` for the first temporary marker. Add one for each subsequent band except the last, which uses `marker`. Compare the first pair with later pairs and the sum with the sweep time. The total can include delays, logging, prewarming and retries. `idle_ms` is the gap since the last recognised update or the end of the last sweep. It does not report the power state.

The file logger checks the size at its first write. If the file already exceeds 256 KiB, it tries to rename it to `nickel-dissolve.log.old`. The active log can grow beyond that threshold.

## Firmware compatibility

This package targets Kobo 4.x with Qt 5. There is no verified minimum firmware version. Check the [hook and symbol tables](src/nickeldissolve.cc) when adding firmware support. Keep the existing hooks and symbol lookups optional and check pointers before use.

The [symbol check](test/syms/main.go) reads `//libnickel <first> <last|*> <symbol>` annotations under `src`. To run it from the project root, use the Go version specified in [test/syms/go.mod](test/syms/go.mod) or a compatible toolchain. The check downloads test data from GitHub and skips unavailable archives that return HTTP 404.

```sh
(cd test/syms && go build -o ../../test.syms .)
(cd src && ../test.syms)
```

The check covers annotated symbols in selected versions of `libnickel`. It cannot verify the `libkobo` ioctl hook, private object layouts or display behaviour. Verify those separately.

## Pull requests and releases

Add a `CHANGELOG.md` entry for user-visible changes under the version that will ship them. Annotate new `libnickel` symbols. State what you checked, whether you used a physical reader or a virtual environment and what remains untested. Include the relevant log excerpt for changes to page turns.

The [release workflow](.github/workflows/release.yml) starts when a tag matching `v*` is pushed. It extracts the text under the exact `## vX.Y` heading matching the tag, up to the next version heading. A missing or empty section stops publication. The workflow adds installation and removal instructions and publishes `KoboRoot.tgz` with the release.
