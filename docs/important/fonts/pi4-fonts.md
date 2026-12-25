# Pi 4 fonts — Iosevka Light (monospace) + Roboto Condensed (UI)

> **Summary:** Iosevka Light is the default monospace font system-wide
> and is forced in Terminator (`Iosevka Light 14`); Roboto Condensed 12
> is the default UI/sans font. Installed by `scripts/install-fonts.sh`
> from pinned, sha256-verified upstream downloads into
> `~/.local/share/fonts/` (Debian trixie has neither font as a package).
> Color emoji come from Debian's `fonts-noto-color-emoji` package
> (apt-installed by the same script); neither pinned font carries
> emoji glyphs, and Terminator/Pango falls back per-glyph.
> The monospace default needs conditional fontconfig matches, not a
> plain alias — Debian's metric aliases otherwise keep Liberation Mono
> ahead of any user prefer. Known side effect: explicit
> "Liberation Mono" requests also resolve to Iosevka.

**Last verified:** 2026-12-25
**Machines:** Pi 4 `rpi4-sap` (Debian 13 trixie aarch64, Terminator 2.1.4, labwc)
**Session log:** [2026-12-25 Pi 4 fonts: Iosevka Light + Roboto Condensed](../../plans/2026/12/25/2026-12-25-pi4-fonts-iosevka-roboto-condensed.md)

## Current state

| Surface | Setting |
| --- | --- |
| Monospace (generic) | Iosevka Light — bold/italic/bold-italic resolve to the matching Iosevka faces |
| Named `Iosevka Light` | Light; `:bold` → Iosevka Bold (Terminator bold text) |
| UI / `sans-serif` / `sans` | Roboto Condensed Regular |
| Terminator `[[default]]` | `font = Iosevka Light 14`, `use_system_font = False` |
| gsettings | interface `Roboto Condensed 12`, monospace `Iosevka Light 11` |
| GTK 3/4 `settings.ini` | `gtk-font-name=Roboto Condensed 12` |
| Font files | `~/.local/share/fonts/iosevka/` (6 faces), `~/.local/share/fonts/roboto-condensed/` (4 faces) |
| Emoji (color) | Noto Color Emoji — Debian package `fonts-noto-color-emoji` in `/usr/share/fonts/truetype/noto/`; Pango fallback from Iosevka, so Terminator settings stay unchanged |
| Deployed fontconfig | `~/.config/fontconfig/fonts.conf` = `config/fontconfig-fonts.conf` (sha256-identical) |

## Install / re-apply

From this repo on the Pi (`~/git/hacker-pi4`):

```bash
scripts/install-fonts.sh   # idempotent; also run by scripts/install.sh
```

The installer downloads pinned builds (Iosevka 34.9.2 unhinted pack —
only Light/LightItalic/Regular/Italic/Bold/BoldItalic are kept; Roboto
Condensed v31 Light/Regular/Bold/Italic), verifies sha256, apt-installs
`fonts-noto-color-emoji` when missing (best-effort: needs root or
passwordless sudo, otherwise it warns and continues), copies
`config/fontconfig-fonts.conf` to `~/.config/fontconfig/fonts.conf`,
runs `fc-cache -f`, seeds Terminator's config from
`config/terminator-config` only when none exists (otherwise patches the
`[[default]]` profile in place; pre-patch backup kept as
`config.bak-before-fonts`), patches GTK 3/4 `settings.ini`, and sets
gsettings. It prints the resolved `monospace`/`sans-serif` defaults at
the end — treat those lines as the first smoke test.

## Verify

```bash
for q in monospace "monospace:bold" "monospace:italic" \
         "Iosevka Light" "Iosevka Light:bold" sans-serif; do
  echo "$q => $(fc-match "$q")"
done
fc-list | grep -ci iosevka          # expect 6
fc-list | grep -ci "roboto condensed"  # expect 4
fc-list | grep -i "noto color emoji"   # expect NotoColorEmoji.ttf (system font)
for cp in 1F525 1F4AF; do printf "U+%s => " "$cp"; fc-match ":charset=$cp"; done  # expect Noto Color Emoji
grep -E "font|use_system" ~/.config/terminator/config
gsettings get org.gnome.desktop.interface font-name            # 'Roboto Condensed 12'
gsettings get org.gnome.desktop.interface monospace-font-name  # 'Iosevka Light 11'
sha256sum ~/.config/fontconfig/fonts.conf config/fontconfig-fonts.conf  # identical
```

Expected headline results: `monospace` → `Iosevka-Light.ttf`,
`monospace:bold` → `Iosevka-Bold.ttf`, `sans-serif` →
`RobotoCondensed-Regular.ttf`, emoji codepoints → `NotoColorEmoji.ttf`.

Two traps when verifying emoji: `fc-match "😀"` is meaningless (the
emoji is parsed as a family name, and the sans alias answers Roboto
Condensed), and `fc-match ":charset=1F600"` returns DejaVu Sans
first because DejaVu happens to carry an outline U+1F600 — use a
codepoint DejaVu lacks (U+1F525 🔥, U+1F4AF 💯) for the fontconfig
check. The decisive check is Pango itself (Terminator/VTE's engine):
itemizing text in an `Iosevka Light 14` context should assign every
emoji run to Noto Color Emoji, including ZWJ sequences:

```bash
python3 - <<'EOF'
import gi
gi.require_version("Pango", "1.0")
gi.require_version("PangoCairo", "1.0")
from gi.repository import Pango, PangoCairo
ctx = PangoCairo.FontMap.get_default().create_context()
fd = Pango.FontDescription.from_string("Iosevka Light 14")
ctx.set_font_description(fd)
text = "hi \U0001F600 \U0001F525 \U0001F469\u200D\U0001F4BB"
b = text.encode("utf-8")
for it in Pango.itemize(ctx, text, 0, len(b), Pango.AttrList(), None):
    seg = b[it.offset:it.offset + it.length].decode("utf-8", "replace")
    print(repr(seg), "=>", it.analysis.font.describe().to_string())
EOF
```

Expect `hi ` → Iosevka Light and each emoji → Noto Color Emoji.

## Why conditional matches (and the Liberation Mono side effect)

A plain `<alias>` prefer for `monospace` does **not** win on Debian:
`60-latin.conf` appends its monospace prefers weak, and
`30-metric-aliases.conf` accept-inserts Liberation Mono **strong-bound
at the pattern head** for Courier New, ahead of any weak user prefer
(confirmed with `FC_DEBUG=1 fc-match monospace` pattern dumps).
`config/fontconfig-fonts.conf` therefore keys on that end state: a
request whose first family is Liberation Mono while a `monospace`
element is still present is a generic-monospace request and gets
Iosevka Light `prepend_first`/strong (bold variants prepend plain
Iosevka; a `target="scan"` rule fixes Iosevka's shipped `spacing=90`
metadata to 100 so spacing-sensitive matching sees it as monospace).

**Side effect:** explicit "Liberation Mono" requests have the same
end-state signature and also resolve to Iosevka (Light, or Bold when
bold). Courier New and DejaVu Sans Mono requests do not match the
trigger and are unaffected. If a future Debian fontconfig reorders the
metric aliases, generic monospace may silently fall back to Liberation
Mono — re-derive the trigger from `FC_DEBUG=1` dumps (the config file's
comments record the mechanism). To remove the defaults entirely:
delete `~/.config/fontconfig/fonts.conf`, run `fc-cache -f`, and reset
the two gsettings keys above.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| `fc-match monospace` → Liberation Mono again | Deployed `fonts.conf` drifted or was never copied: compare sha256 (above), re-run `scripts/install-fonts.sh`. A stale on-Pi repo copy deployed over a fresh one produces exactly this — verify hashes on both sides after any rsync. |
| Terminator still shows the old font | Running instances keep their in-memory font; relaunch Terminator. Confirm `font = Iosevka Light 14` + `use_system_font = False` in its config first. |
| Bold text looks Light instead of Bold | Named-`Iosevka Light:bold` rule missing/stale in the deployed `fonts.conf` (see conditional matches above); `fc-match "Iosevka Light:bold"` should give `Iosevka-Bold.ttf`. |
| Panel/UI font unchanged | gsettings is live (no restart needed); check `gtk-font-name` in both `~/.config/gtk-3.0/settings.ini` and `gtk-4.0/`, and that the Roboto Condensed faces are installed (`fc-list` count above). |
| Font missing entirely | Re-run the installer (pinned downloads, sha256-checked); check network/DNS to the upstream hosts from the Pi. |
| Emoji show as tofu/blank in Terminator | `fonts-noto-color-emoji` missing (Iosevka/Roboto Condensed have no emoji glyphs): `dpkg -s fonts-noto-color-emoji`, re-run the installer or `sudo apt-get install -y fonts-noto-color-emoji`, then relaunch Terminator (a running instance keeps its old in-memory fontset). Verify with the charset/Pango checks above — not `fc-match "😀"`. |
