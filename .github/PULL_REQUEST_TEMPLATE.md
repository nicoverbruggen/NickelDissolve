## What & why

<!-- What does this change, and what problem does it solve? Link the issue if there is one. -->

## Tested on

<!-- State which checks ran on a reader or in a virtual environment. For a build-only check, say so. -->

- Device:
- Firmware:

## Log

<!-- Paste the startup block and relevant lines from KOBOeReader/.adds/nickel-dissolve/nickel-dissolve.log if available. Review them for private information first. For animation traces use nds_mode:sweep and nds_log:1, then restart. Use nds_mode:observe for comparison without animation. -->

```text

```

## Checklist

- [ ] `CHANGELOG.md` has an entry under the heading for the version this will ship in (required for user-visible changes).
- [ ] New/changed libnickel symbols carry a `//libnickel <first> <last|*> <symbol>` annotation.
- [ ] All hooks/dlsyms remain `.optional = true` and are null-checked at the use site.
- [ ] `./build.sh` succeeds.
