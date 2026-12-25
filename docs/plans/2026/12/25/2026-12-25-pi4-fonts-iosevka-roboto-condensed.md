# Pi 4 fonts: Iosevka Light (monospace) + Roboto Condensed (UI)

**Date:** 2026-12-25
**Status:** Implemented, deployed on the Pi (`rpi4-sap` / `pi4e`, Debian 13
trixie aarch64, Terminator 2.1.4) and verified with `fc-match` matrix,
`gsettings`, and on-disk config hashes. Changes are uncommitted in this
repo (`scripts/install-fonts.sh`, `config/fontconfig-fonts.conf`,
`config/terminator-config`, one line in `scripts/install.sh`, README
Fonts section — the runbook).
**Request:** install Iosevka and Roboto Condensed on the Pi; make
Iosevka Light the default monospace font and force Terminator to use it;
make Roboto Condensed the default UI font. Constraints from the desk:
size 14 stays for Terminator, UI size 12 (matching the previous Nunito
Sans Light 12), everything headless over SSH (no local keyboard/mouse).

## Final state (verified)

| Surface | Setting |
| --- | --- |
| `fc-match monospace` | `Iosevka-Light.ttf: "Iosevka" "Light"` |
| `monospace:bold` / `:italic` / `:bold:italic` | Iosevka Bold / Light Italic / Bold Italic |
| Named `Iosevka Light` (+bold/italic) | Light / Bold / Light Italic (bold text in Terminator gets the Bold face) |
| `fc-match sans-serif`, `sans` | `RobotoCondensed-Regular.ttf: "Roboto Condensed" "Regular"` |
| Terminator `[[default]]` | `font = Iosevka Light 14`, `use_system_font = False` (backup: `config.bak-before-fonts`) |
| gsettings | interface `'Roboto Condensed 12'`, monospace `'Iosevka Light 11'` |
| GTK 3/4 `settings.ini` | `gtk-font-name=Roboto Condensed 12` |
| Installed faces | 6 Iosevka + 4 Roboto Condensed under `~/.local/share/fonts/` |
| Courier New / DejaVu Sans Mono requests | unchanged (Liberation Mono / DejaVu Sans Mono) |
| Deployed `fonts.conf` sha256 | identical to `config/fontconfig-fonts.conf` in this repo |

`scripts/install-fonts.sh` is pinned and sha256-verified (Iosevka 34.9.2
unhinted pack `PkgTTF-Unhinted-Iosevka-34.9.2.zip`, sha256 `98d75a7d…`;
Roboto Condensed v31 static TTFs), idempotent, extracts only the six
needed Iosevka faces (~8.5 MB each) instead of vendoring ~50 MB, runs
`fc-cache -f`, seeds Terminator config only if none exists (otherwise
patches the profile in place), patches GTK settings, and sets gsettings
(exporting `DBUS_SESSION_BUS_ADDRESS` when the socket exists).

## Trials and errors

1. **No Debian packages.** `apt-cache search` finds neither font in
   trixie (`fonts-roboto-unhinted` is regular Roboto). → Pinned upstream
   downloads in the installer; nothing vendored into git.

2. **Plain fontconfig alias lost to Liberation Mono — repeatedly.**
   `<alias><family>monospace</family><prefer>Iosevka Light</prefer>`,
   `<prepend>`, `<prepend_first>` (user conf and `conf.d/25`/`99`
   variants) all still resolved `monospace` to Liberation Mono.
   `FC_DEBUG=1` pattern dumps showed why: Debian's `60-latin.conf`
   appends its monospace prefers *weak*, and `30-metric-aliases.conf`
   then **accept-inserts Liberation Mono strong-bound at the pattern
   head** for Courier New — ahead of any weak user prefer. A weak prefer
   can never outrank a strong head insertion, however early the file.

3. **`qual="first"` on `monospace` also failed.** By the time user rules
   run, the metric accept has already put Liberation Mono first, so
   "first == monospace" never matches a generic request. An
   `<edit mode="delete">` attempt only produced a fontconfig warning
   (`Expression doesn't take any effects for delete`) and no effect.

4. **Fix: key on the end state.** After substitution a *generic*
   monospace request is recognisable as "Liberation Mono first **and** a
   `monospace` element still present deep in the pattern". Those get
   `prepend_first` strong `Iosevka Light`/`Iosevka`; weight>100 variants
   prepend plain `Iosevka` so Bold faces win (including named
   `Iosevka Light:bold`, which is Terminator's bold-text path); a `scan`
   rule assigns Iosevka `spacing=100` (shipped as 90/charcell) so
   spacing-sensitive matching treats it as monospace. Verified matrix
   above. **Side effect, documented in the config:** explicit
   "Liberation Mono" requests also resolve to Iosevka (same end-state
   signature); Courier New and DejaVu Sans Mono do not match the
   trigger and are unaffected. Risk retained: a future Debian
   fontconfig reordering could invalidate the trigger — the comments in
   `config/fontconfig-fonts.conf` record the mechanism so it can be
   re-derived with `FC_DEBUG=1`.

5. **Deploy-path blunder (caught by verification).** One `rsync` flattened
   files into the Pi repo root instead of `config/`/`scripts/`, so the
   installer deployed its stale on-Pi copy and monospace temporarily
   fell back to Liberation Mono. Fixed paths, removed the stray flat
   files, redeployed — the installer itself then printed the correct
   defaults, and the deployed `fonts.conf` hash matches this repo.
   Lesson: after any rsync to the Pi, confirm with `sha256sum` on both
   sides before trusting the deploy; the installer's own summary line is
   a cheap oracle.

6. **Visual check was inconclusive, and a running app was disturbed.**
   A `grim` screenshot showed the user's pre-existing, long-running
   Terminator/TAB WISE still on its old in-memory font (config applies
   on next launch — expected); a second capture was black/unusable.
   Worse, that pre-existing Terminator instance disappeared during the
   timed visual-check launches (most plausibly ended by the
   `timeout 35 terminator` signal reaching the delegated single
   instance). Labwc and the seat session stayed alive; TAB WISE keeps
   groups/tabs on disk, so reopening Terminator restores it. Lesson:
   **do not `timeout`-launch a single-instance GUI app into a live
   session** — the timeout signal can reach the pre-existing instance.
   Prefer `fc-match`/config evidence (Pango uses the same fontconfig
   lookup) over screenshots for font verification.

## Lessons

- On Debian, read `FC_DEBUG=1 fc-match` pattern dumps before guessing at
  alias precedence: binding (strong/weak) and insertion order in
  `30-*`/`60-*` system files decide most "my alias is ignored" cases.
- Test the full matrix (generic + bold/italic + named-light-bold +
  explicit-other-fonts), not just the headline `fc-match monospace`.
- Keep the installer boring and self-verifying: pinned hashes, summary
  printout of resolved defaults, idempotent re-runs (this one ran 3×).
- Headless GUI verification has blast radius; config-level oracles
  (`fc-match`, `gsettings get`, hashes) are safer than launching apps.

## Follow-up (same day): emoji missing in Terminator

**Report:** emoji did not render in the `ssh pi4e` Terminator.

**Diagnosis:** no emoji font was installed on the Pi at all
(`fc-list | grep -i emoji` empty). Neither Iosevka nor Roboto
Condensed carries emoji glyphs, so anything beyond DejaVu's partial
outline coverage (e.g. U+1F525 🔥, U+1F4AF 💯, ZWJ sequences) had no
font to fall back to and showed as tofu/blank.

**Fix:** `sudo apt-get install -y fonts-noto-color-emoji`
(2.051-0+deb13u1, trixie main — this font *is* packaged, unlike
Iosevka/Roboto Condensed). No fontconfig or Terminator change needed:
Pango/VTE falls back per-glyph, and the package's
`70-no-bitmaps-except-emoji.conf` permits the bitmap strike. The
repo installer now does this step itself (best-effort apt install
when root/passwordless sudo is available, warning otherwise) and
prints an `emoji:` line in its summary.

**Verification:** fontconfig — `fc-list` shows
`NotoColorEmoji.ttf`, and `:charset=1F525` / `:charset=1F4AF` resolve
to Noto Color Emoji. Decisively, Pango itemization in an
`Iosevka Light 14` context (the exact engine Terminator uses, driven
headlessly via `PangoCairo.FontMap` + `Pango.itemize`) assigns
😀/🔥/💯/✅/❤️/⭐ and the 👩‍💻 ZWJ sequence to Noto Color Emoji
while ASCII and ✓/→ stay in Iosevka Light. Script is recorded in the
runbook's Verify section. A running Terminator keeps its in-memory
fontset, so it needs a relaunch to pick the new font up — it was not
restarted for the user.

**Traps hit while verifying:**

- `fc-match "😀"` returns Roboto Condensed: the emoji is parsed as a
  *family name* and the sans alias answers. It says nothing about
  glyph coverage.
- `fc-match ":charset=1F600"` returns DejaVu Sans even after the fix,
  because DejaVu carries an outline U+1F600 and fontconfig sorts it
  first for that charset query — while Pango's fontset loading
  prefers the color font. For fontconfig-level emoji checks use a
  codepoint DejaVu lacks (1F525, 1F4AF); for ground truth use Pango
  itemization, not `fc-match`.
- Probing Pango from PyGObject took three attempts: `Pango.Context()`
  alone has no font map (`context->font_map != NULL` criticals) —
  use `PangoCairo.FontMap.get_default().create_context()`; the run
  font is `item.analysis.font.describe()`, not `glyphs.font`.

**Lesson:** "default font X" installs (Iosevka/Roboto Condensed) say
nothing about fallback coverage. A terminal font setup is only done
when the fallback *glyph* story is checked per character class —
emoji are a separate font by design, on every platform.
