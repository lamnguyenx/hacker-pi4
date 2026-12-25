# hacker-pi4

Pi 4 (`rpi4-sap`) appliance: a detached labwc desktop on a portrait HDMI panel (`ltm tv`, 1080×2160@60), operated headless from the Mac over SSH + Deskflow (no physical keyboard/mouse on the Pi). This repo is the source of truth for the panel fix (corrected EDID baked into initramfs), the artificial-brightness overlay and dock slider, the dark theme, and the Pi-side configs/scripts that deploy them.

## Layout

- `docs/important/` — standing runbooks, one topic subdir per system (`display/`, `fonts/`, `network/`)
- `docs/plans/` — dated session logs with trials, errors and lessons (screenshots alongside)
- `src/` — dimmer C sources (`dimmer`, `dimmer-popup`) + the wlr-layer-shell protocol XML
- `scripts/` — executables deployed to `~/bin` on the Pi (`bright`, `dimmer-start`, `bright-slider`) plus `build-dimmer.sh` / `install.sh` / `install-fonts.sh`
- `config/` — deployable files: corrected EDID, kanshi profile, `wf-panel-pi.ini`, labwc autostart/themerc, dock `bright.desktop`, fontconfig generics + Terminator seed (`fontconfig-fonts.conf`, `terminator-config`)

## Quickstart

On the Pi, from a clone of this repo:

```sh
scripts/build-dimmer.sh   # compile dimmer + dimmer-popup into ~/bin
scripts/install.sh        # deploy scripts/configs; wire autostart + dock button
scripts/install-fonts.sh  # fonts only (also run by install.sh): Iosevka Light + Roboto Condensed + Noto Color Emoji (apt)
```

## Fonts

`scripts/install-fonts.sh` downloads pinned, sha256-verified builds into `~/.local/share/fonts/` (Iosevka 34.9.2 unhinted pack — only the Light/Regular/Bold faces are kept; Roboto Condensed v31 Light/Regular/Bold/Italic), then sets the defaults and is safe to re-run:

- **Monospace = Iosevka Light**: fontconfig `monospace` prefer (`config/fontconfig-fonts.conf` → `~/.config/fontconfig/fonts.conf`), gsettings `monospace-font-name`, and forced in Terminator's `[[default]]` profile (`font = Iosevka Light 14`, `use_system_font = False` — seeded from `config/terminator-config` only when no config exists yet, otherwise patched in place). Running Terminators pick it up on next launch.
- **UI = Roboto Condensed**: fontconfig `sans`/`sans-serif` prefer, gsettings interface `font-name`, and `gtk-font-name` in GTK 3/4 `settings.ini`. The panel follows gsettings live.
- **Emoji = Noto Color Emoji**: neither pinned font carries emoji glyphs, so the installer apt-installs Debian's `fonts-noto-color-emoji` package (best-effort, needs root/passwordless sudo). Terminator/Pango falls back per-glyph, so emoji render in color without changing the Iosevka setting.

Verify: `fc-match monospace` → Iosevka Light, `fc-match sans-serif` → Roboto Condensed, `fc-match ":charset=1F525"` → Noto Color Emoji. (The monospace rules in `config/fontconfig-fonts.conf` are conditional matches, not a plain alias — Debian's metric aliases otherwise keep Liberation Mono ahead of any user prefer; explicit Liberation Mono requests therefore also resolve to Iosevka.) Runbook: [Pi 4 fonts](docs/important/fonts/pi4-fonts.md).

Then set brightness from the Mac (`ssh pi4`) or the dock sun slider:

```sh
ssh pi4 '~/bin/bright 70'   # artificial brightness 5-100 (100 = off)
ssh pi4 '~/bin/bright'      # show current level
```

Verify after a reboot (`ssh pi4 'sudo systemctl reboot'`): screen auto-on at the exact 165 MHz EDID timing, scale 1.5 transform 180, dimmed — see the [display runbook](docs/important/display/pi4-ltm-tv-display-fix.md).

## Docs

### [display/](docs/important/display/)

- [Pi 4 “ltm tv” display — EDID fix and scale rules](docs/important/display/pi4-ltm-tv-display-fix.md): EDID-in-initramfs setup, verify commands, the scale-2.0 ban, artificial brightness + dock slider, dark theme, triage order. Read when the panel is dark, wrong-sized, or clicks die.

### [fonts/](docs/important/fonts/)

- [Pi 4 fonts — Iosevka Light + Roboto Condensed](docs/important/fonts/pi4-fonts.md): pinned installs, Liberation Mono side effect, emoji fallback, verify commands. Read when text or emoji render in the wrong font (or as tofu).

### [network/](docs/important/network/)

- [NUC ↔ Pi 4 direct Ethernet](docs/important/network/nuc-pi4-direct-ethernet.md): static `192.168.100.0/24` link, EEE off, `ssh pi4` / `pi4e` / `nuc` access paths. Read when reaching the Pi or NUC is the problem.

## Elsewhere

- Dated log of the whole display bring-up (trials, dead ends, lessons): [2026-12-25 Pi 4 ltm tv HDMI fix](docs/plans/2026/12/25/2026-12-25-pi4-ltm-tv-hdmi-edid-scale-fix.md)
- Fonts design log (fontconfig metric-alias saga, trials, lessons): [2026-12-25 Pi 4 fonts: Iosevka Light + Roboto Condensed](docs/plans/2026/12/25/2026-12-25-pi4-fonts-iosevka-roboto-condensed.md); runbook: [Pi 4 fonts](docs/important/fonts/pi4-fonts.md)
- History before this repo (Oct–Dec 2026) lives in the `xdgg-private` dotfiles checkout (`Pi4/`, `docs/important/`); this repo supersedes it for Pi4 work.
