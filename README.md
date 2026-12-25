# hacker-pi4

Pi 4 (`rpi4-sap`) appliance: a detached labwc desktop on a portrait HDMI panel (`ltm tv`, 1080×2160@60), operated headless from the Mac over SSH + Deskflow (no physical keyboard/mouse on the Pi). This repo is the source of truth for the panel fix (corrected EDID baked into initramfs), the artificial-brightness overlay and dock slider, the dark theme, and the Pi-side configs/scripts that deploy them.

## Layout

- `docs/important/` — standing runbooks, one topic subdir per system (`display/`, `network/`)
- `docs/plans/` — dated session logs with trials, errors and lessons (screenshots alongside)
- `src/` — dimmer C sources (`dimmer`, `dimmer-popup`) + the wlr-layer-shell protocol XML
- `scripts/` — executables deployed to `~/bin` on the Pi (`bright`, `dimmer-start`, `bright-slider`) plus `build-dimmer.sh` / `install.sh`
- `config/` — deployable files: corrected EDID, kanshi profile, `wf-panel-pi.ini`, labwc autostart/themerc, dock `bright.desktop`

## Quickstart

On the Pi, from a clone of this repo:

```sh
scripts/build-dimmer.sh   # compile dimmer + dimmer-popup into ~/bin
scripts/install.sh        # deploy scripts/configs; wire autostart + dock button
```

Then set brightness from the Mac (`ssh pi4`) or the dock sun slider:

```sh
ssh pi4 '~/bin/bright 70'   # artificial brightness 5-100 (100 = off)
ssh pi4 '~/bin/bright'      # show current level
```

Verify after a reboot (`ssh pi4 'sudo systemctl reboot'`): screen auto-on at the exact 165 MHz EDID timing, scale 1.5 transform 180, dimmed — see the [display runbook](docs/important/display/pi4-ltm-tv-display-fix.md).

## Docs

### [display/](docs/important/display/)

- [Pi 4 “ltm tv” display — EDID fix and scale rules](docs/important/display/pi4-ltm-tv-display-fix.md): EDID-in-initramfs setup, verify commands, the scale-2.0 ban, artificial brightness + dock slider, dark theme, triage order. Read when the panel is dark, wrong-sized, or clicks die.

### [network/](docs/important/network/)

- [NUC ↔ Pi 4 direct Ethernet](docs/important/network/nuc-pi4-direct-ethernet.md): static `192.168.100.0/24` link, EEE off, `ssh pi4` / `pi4e` / `nuc` access paths. Read when reaching the Pi or NUC is the problem.

## Elsewhere

- Dated log of the whole display bring-up (trials, dead ends, lessons): [2026-12-25 Pi 4 ltm tv HDMI fix](docs/plans/2026/12/25/2026-12-25-pi4-ltm-tv-hdmi-edid-scale-fix.md)
- History before this repo (Oct–Dec 2026) lives in the `xdgg-private` dotfiles checkout (`Pi4/`, `docs/important/`); this repo supersedes it for Pi4 work.
