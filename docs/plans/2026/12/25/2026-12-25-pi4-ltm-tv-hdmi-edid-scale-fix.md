# Pi 4 “ltm tv” HDMI display: broken EDID, odd-hsync rejection, and the scale-2.0 click bug

> **Summary:** The Pi 4 (`rpi4-sap`) drives a portrait 70×140 mm panel (`Litronic Inc ltm tv`,
> 1080×2160) on HDMI-A-2. Its EDID yields **zero kernel modes**, so labwc booted headless and
> every hotplug left the output disabled. A corrected EDID (broken CEA block and bogus standard
> timings removed, ranges widened, and one deliberate tweak — hsync width 45→46 so `hsync_end`
> is even) is now loaded via `drm.edid_firmware` from the initramfs, and the panel runs at its
> exact EDID timing **1080×2160@60, 165.000 MHz**, transform **180°**, scale **1.5** — all
> persistent across cold reboots.
>
> Two separate bugs were stacked: (1) the vc4 encoder rejects the EDID mode as `MODE_H_ILLEGAL`
> because `hsync_end=1195` is odd, and (2) at output **scale 2.0** labwc view/SSD hit-testing
> silently fails (window clicks, drag, maximize dead; layer-shell topbar unaffected). Scale
> 1.0 and fractional 1.5 both work. **Do not set scale 2.0 on this machine.**

**Date:** 2026-12-25
**Machines:** Pi 4 `rpi4-sap` (Debian 13 trixie, kernel `6.18.34+rpt-rpi-v8`, labwc 0.9.7,
wlroots 0.19.1+rpt4), controlled from Mac over `ssh pi4`; user input via Deskflow
(`deskflow-wlr`, a custom Wayland client build in `~/git4/deskflow-wlr` on the Pi — read-only
review only, no code changes there in this session)
**Input:** previous session export [conversation-2026-12-25-014528.txt](conversation-2026-12-25-014528.txt)
**Runbook:** [docs/important/display/pi4-ltm-tv-display-fix.md](../../../../important/display/pi4-ltm-tv-display-fix.md)
**Artifacts:** [ltm-tv-fixed.edid](../../../../../config/ltm-tv-fixed.edid) (128 B, md5
`e63d255b0aa609ff12b801f0cf1df0c8`), debug screenshots in [Pi4/](./) (`hdmi-*.png`)

## Final state (verified by cold reboot + physical confirmation by the user)

| Item | Value |
|---|---|
| Connector | `HDMI-A-2` (second micro-HDMI port), `status=connected enabled=enabled` |
| Mode | `1080x2160@60Hz`, driven clock **165000 kHz** (panel's exact EDID timing, htotal 1250 × vtotal 2200) |
| Transform / scale | `180` / **`1.5`** (kanshi profile, see below) |
| Wallpaper | pure black (`~/Pictures/black.png`, pcmanfm configs) |
| EDID override | `drm.edid_firmware=HDMI-A-2:ltm-tv-fixed.edid` in `/boot/firmware/cmdline.txt`; file in `/lib/firmware/` **and baked into initramfs** |
| User confirmations | screen auto-on after reboot ✓ · jaggedness gone ✓ · gap/crop above taskbar gone ✓ · drag/buttons work at 150% ✓ |

Open item, unrelated to the EDID work: `vcgencmd get_throttled` repeatedly reads `0x50000`
(under-voltage since boot) — the PSU/cable is marginal and should be a proper 5 V 3 A supply.

## Timeline and trials

### 1. Previous session (from the conversation export)

- **Symptom:** HDMI plugged in after boot → no output. Boot had been headless, so labwc ran on a
  fake `NOOP-1` output only; both DRM connectors read `disconnected`.
- **Hotplug:** after a port change, `HDMI-A-2` registered as connected — but with **zero modes**
  and labwc `Enabled: no`. Kernel logged `Cannot find any crtc or sizes` on each attempt.
- **EDID dump (256 B, both checksums valid, cable/port/power proven good):**
  - One detailed timing: 1080×2160@60, pixel clock 165 MHz (htotal 1250, vtotal 2200, hsync 70/45/55, vsync 25/10/5).
  - One bogus standard timing; established timings empty.
  - CEA extension block with **no video data block** (only an audio block) — contributes no modes.
  - Range descriptor is a single point: 60–60 Hz V, 132–132 kHz H, max dotclock 170 MHz (via `edid-decode`).
- **Runtime workaround:** `wlr-randr --output HDMI-A-2 --on --custom-mode 1080x2160@60Hz`
  brought the picture up, but at wlroots' invented CVT timing **198.5 MHz** (1480×2237 totals).
  Framebuffer screenshots were clean; the physical panel showed jagged/scaled edges, a gap above
  the taskbar at normal rotation, and wrap-around cropping at 180°. Diagnosis at the time:
  timing mismatch between driven CVT and the panel's exact 165 MHz EDID timing.
- **Rotation/scale fiddling:** 180° vs normal confusion (panel app counter-rotates; see E11),
  scale trials 4.0 (taskbar overflow, logical width 270) → 2.0 (fits).
- **First permanent attempt:** corrected EDID vA (strip CEA extension + bogus standard timings,
  keep DTD and range descriptor), installed to `/lib/firmware/ltm-tv-fixed.edid`, cmdline param
  added, reboot → kernel: `Direct firmware load for ltm-tv-fixed.edid failed with error -2`.
  vc4 probes before the root filesystem exists, so the file must live in the initramfs.
- **Fix:** initramfs hook `/etc/initramfs-tools/hooks/ltm-edid` copies the EDID in;
  `update-initramfs -u -k all` rebuilt; `lsinitramfs` verified `usr/lib/firmware/ltm-tv-fixed.edid`
  in both images. Session ended here with a reboot pending, after setting the black wallpaper.

### 2. This session: reboot shows the EDID loads but still yields zero modes

- Read the exported conversation, confirmed pre-reboot state over SSH (cmdline param present,
  EDID file md5 matches, hook present, EDID present in initramfs), then rebooted pi4.
- Result: **no** firmware-load error (override now loads; sysfs EDID is 128 B and byte-identical
  to the firmware file), but connectors still listed **no modes**, labwc left HDMI-A-2 disabled,
  and `Cannot find any crtc or sizes` persisted. Restored the picture with the runtime
  custom-mode workaround (still 198500 kHz) while debugging.
- Note: `/tmp` is wiped at reboot — the previous session's `/tmp/decode_edid.py` and EDID dumps
  were gone; the sysfs EDID was re-dumped instead. Installed `edid-decode` via apt for an
  authoritative parse (it reads the range descriptor as 60–60 Hz / 132–132 kHz / 170 MHz).

### 3. Range-descriptor trial (variant B) — still rejected

- Prime suspect was the single-point range descriptor: the mode's horizontal frequency is
  exactly 132.000 kHz and vertical exactly 60.000 Hz, i.e. precisely on every boundary.
- Variant B widened the ranges only (50–75 Hz, 30–200 kHz, 400 MHz max clock; DTD untouched),
  pushed live via debugfs `edid_override`. Still zero modes.
- Enabled DRM debug (`echo 0x1e > /sys/module/drm/parameters/debug`) and found a working
  live reprobe trigger: writing to sysfs connector `status` returns `EINVAL` to the writer
  yet logs `force updated … or reprobing` and re-runs `drm_helper_probe_single_connector_modes`.
  (debugfs `force` is newline-sensitive and only accepted `unspecified` here — a dead end.)
- Decisive log line:

  ```
  [drm:drm_mode_prune_invalid] Rejected mode: "1080x2160": 60 165000 1080 1150 1195 1250 2160 2185 2195 2200 0x48 0xa (H_ILLEGAL)
  ```

  The kernel parses the timing perfectly (165000 kHz, correct totals) and then a mode-valid
  hook rejects it. The widened-range variant produced the identical rejection, exonerating
  the range descriptor.

### 4. Root cause in the vc4 driver: odd `hsync_end` → `MODE_H_ILLEGAL`

Fetched the exact kernel source (`raspberrypi/linux`, branch `rpi-6.18.y`,
`drivers/gpu/drm/vc4/vc4_hdmi.c`):

```c
static enum drm_mode_status
vc4_hdmi_encoder_mode_valid(struct drm_encoder *encoder,
                            const struct drm_display_mode *mode)
{
    struct vc4_hdmi *vc4_hdmi = encoder_to_vc4_hdmi(encoder);

    if (vc4_hdmi->variant->unsupported_odd_h_timings &&
        !(mode->flags & DRM_MODE_FLAG_DBLCLK) &&
        ((mode->hdisplay % 2) || (mode->hsync_start % 2) ||
         (mode->hsync_end % 2) || (mode->htotal % 2)))
        return MODE_H_ILLEGAL;

    return MODE_OK;
}
```

This panel's mode: `hdisplay=1080` (even), `hsync_start=1150` (even),
**`hsync_end=1195` (odd)** — 1080 + front porch 70 + sync width 45 — `htotal=1250` (even).
One odd value is enough to reject the whole mode. This also explains the *original* EDID:
the panel's only detailed timing was always unusable on Pi 4 vc4, independent of the broken
CEA block and bogus standard timing.

(The CVT custom mode worked because wlroots' CVT timings are all-even: 1168/1280/1480.)

### 5. Variant C: sync width 45 → 46 (live test, then permanent)

- One-byte EDID change on top of variant B: DTD0 hsync width 45→46 (file offset 63),
  so `hsync_end=1196` (even) and back porch 55→54. Pixel clock, totals, active area,
  and refresh are **identical** — still exactly 165.000 MHz.
- Live test without reboot: write variant C to
  `/sys/kernel/debug/dri/1/HDMI-A-2/edid_override`, trigger reprobe via sysfs `status` write.
  Result — mode accepted, no `Rejected` line:

  ```
  [drm:drm_helper_probe_single_connector_modes] Probed mode: "1080x2160": 60 165000 1080 1150 1196 1250 2160 2185 2195 2200 0x48 0xa
  ```

  sysfs `modes` now lists `1080x2160`.
- **Side episode:** toggling the output off and back on with `--custom-mode` crashed labwc
  (`head_send_state: Assertion 'found' failed` in `wlr_output_management_v1`), LightDM fell
  back to the greeter. `systemctl restart lightdm` restored the autologin session cleanly.
  Nothing persisted; the fresh labwc then auto-enabled the EDID mode at 165000 kHz on its own —
  first proof the override works end-to-end (compositor side).
- **Permanent install:** variant C → `/lib/firmware/ltm-tv-fixed.edid` (backup of vA kept in
  `/tmp` on the Pi), `update-initramfs -u -k all`, then verified by *extracting* the initramfs
  (`unmkinitramfs`) and md5-matching the embedded EDID:
  `e63d255b0aa609ff12b801f0cf1df0c8` — identical in `/lib/firmware`, initramfs, and sysfs.

### 6. Cold-boot verification (two more reboots)

- **Reboot 2:** no firmware errors, connector mode present at kernel level, labwc auto-enabled
  `1080x2160@60 (preferred, current)` at 165000 kHz with no manual steps. One failure surfaced:
  kanshi was not running, so scale reset to 1.0. Cause: my kanshi profile used the bare-mode
  syntax `output HDMI-A-2 1080x2160@60Hz …`, which this kanshi version rejects
  (`unknown directive '1080x2160@60Hz'`) — it exited at autostart. Fixed form:
  `output HDMI-A-2 mode 1080x2160@60Hz scale 2 transform normal position 0,0`
  (verified by running kanshi: `applying profile … configuration … applied`).
- **Reboot 3:** fully automatic — EDID loaded from initramfs, labwc auto-enabled at
  165000 kHz, kanshi running from autostart and applying scale 2. No `Cannot find any crtc`,
  no firmware errors. User confirmed on the physical panel: screen came up by itself ✓,
  jaggedness gone ✓, gap/crop above taskbar gone ✓. (The gap/wrap/jaggy symptoms all track
  the wrong 198.5 MHz CVT timing; the framebuffer had been clean all along.)
- **Rotate 180°:** at the user's request, `wlr-randr --transform 180` and kanshi profile
  updated to `transform 180` so it persists.

### 7. New symptom: windows can't be dragged/maximized-clicked; dock works

- User report: LXTerminal opens, but the window cannot be dragged or maximized; clicks on the
  topbar/dock (e.g. wifi button) work, "the rest can't be clicked with mouse".
- **Input path inventory:** `/proc/bus/input/devices` shows **no physical mouse/keyboard/touch**
  — the only pointer is Deskflow (`deskflow-core client`, custom `deskflow-wlr` build on the Pi,
  autostart `~/bin/deskflow-start`). No uinput devices. So Deskflow's virtual pointer/keyboard
  (wlroots protocols) *is* the mouse.
- **Deskflow code review (read-only):** `WlrComputer::fakeMouseMove` sends
  `zwlr_virtual_pointer_v1_motion_absolute(px, py, m_w, m_h)` in logical layout coords
  (540×1080 at scale 2); `fakeMouseRelativeMove` sends relative motion;
  `fakeMouseButton` maps Deskflow buttons to evdev (`BTN_LEFT=0x110` etc.) and frames correctly.
  Secondary mode takes no pointer lock (capture/lock is primary-only). Nothing obviously wrong.
- **wlroots mapping analysis:** virtual-pointer absolute coords are normalized, then
  `wlr_cursor` applies `apply_output_transform` **only if the device/cursor is mapped to an
  output** (`get_mapped_output`). Labwc never calls `wlr_cursor_map_to_output`
  (checked `src/input/cursor.c` + `seat.c` in labwc master: no matches), so no transform is
  applied to Deskflow's already-logical coordinates. Empirically confirmed: `grim -c` captures
  with the user aiming at the LXTerminal maximize button showed the cursor exactly on it.
  Coordinates were never the problem.
- **Independent test client:** used `wlrctl pointer move/click` (same
  `zwlr_virtual_pointer` protocol, different client) to isolate compositor vs input source:
  - Relative moves land exactly (verified by `grim -c`).
  - Click on Control Centre sidebar ("Display", XWayland client area): **no effect**.
  - Click on LXTerminal text area: **no focus switch**.
  - Click on LXTerminal SSD maximize button: **no maximize**.
  - Control: click on topbar volume icon: **works** (popup opened).
  → Same failure without Deskflow involved. **Deskflow exonerated.**
- **Panel-swap test:** killed `wf-panel-pi` by PID (it was suspected of swallowing pointer
  events below the topbar) and retried the maximize click: still dead. Panel relaunched.
  **Panel exonerated.** (An earlier `pkill -f` attempt matched my own SSH shell's command line
  and killed it plus the panel's lwrespawn parent — see E9.)
- **Transform test:** with kanshi paused, set transform `normal` and clicked maximize:
  still dead. Restored 180°. **Transform exonerated.**
- **First scale-1 test — flawed:** cursor happened to sit on the *Control Centre* titlebar
  (topmost window), not LXTerminal's button, so the dead click proved nothing. Lesson E10.
- **Clean scale-1 test:** raised LXTerminal via `wlrctl toplevel focus x-terminal-emulator`,
  set scale 1, verified aim with `grim -c` (cursor on the ^ button), clicked: **window
  maximized**. Pointer path works at scale 1.
- **Scale 1.5 test:** user dragged the window and clicked buttons at 150% — **works**.
- **Conclusion:** output **scale 2.0** specifically breaks labwc view/SSD hit-testing
  (layer-shell surfaces unaffected). Scale 1.0 and fractional 1.5 work. Final setting locked
  into kanshi: `scale 1.5 transform 180`. Exact buggy line not pinned (see “Why 200% fails”);
  the empirical boundary is clean and reproducible.

### Why 200% fails (empirical boundary; mechanism inferred)

- Facts: at scale 2.0, cursor rendering/motion and layer-shell clicks are correct, but
  buttons on XWayland client areas and labwc SSD buttons never take effect — as if the hit
  test never finds the view/SSD node under the cursor. At scale 1.0 and 1.5 the identical
  clicks work. Transform (180 vs normal) makes no difference.
- Inference (not proven line-by-line): labwc hit-tests via `wlr_scene_node_at`
  (`get_cursor_context` in `src/desktop.c`) and then interprets the returned node-local
  `sx/sy` against SSD/view geometry. Somewhere in the wlroots 0.19 scene-buffer /
  preferred-buffer-scale handling (`wlr_surface_set_preferred_buffer_scale(ceil(scale))` in
  `types/scene/surface.c`), the integer-scale-2.0 path misplaces view/SSD hit boxes relative
  to logical cursor coordinates, while fractional scales (which take the fractional-scale
  path) stay consistent. Layer-shell input doesn't go through that labwc view path, hence
  the dock surviving.
- Practical rule for this machine: **never scale 2.0**; 1.5 is the largest verified-working
  enlargement. 1.75 was not tested (offered, user satisfied at 1.5).

## Errors and mishaps

- **E1 — `stat` size of sysfs EDID is misleading.** `/sys/class/drm/card1-HDMI-A-2/edid`
  reports 0 bytes via `stat` (sysfs generic size) while actually containing 256 B (original)
  or 128 B (override). Always read/copy the content (`sudo cat …/edid | wc -c`), never trust stat.
- **E2 — EDID firmware override must be in the initramfs.** First reboot failed with
  `Direct firmware load for ltm-tv-fixed.edid failed with error -2`: vc4 probes at ~2 s,
  before the root filesystem is mounted. `/lib/firmware/` alone is not enough for
  `drm.edid_firmware` on built-in-at-probe drivers; bake it in with an initramfs hook.
- **E3 — CVT custom modes invent the wrong timing.** `wlr-randr --custom-mode 1080x2160@60Hz`
  drove 198.5 MHz (1480×2237) instead of the panel's 165 MHz (1250×2200). Result: picture up
  but jagged, shifted (gap above taskbar), wrapping/cropping when rotated. Framebuffer
  captures looked perfect throughout — the artifact was purely the driven timing (E13).
- **E4 — The single-point range descriptor was a red herring.** 60–60 Hz / 132–132 kHz limits
  with the mode sitting exactly on both boundaries looked guilty. Widening them (variant B)
  changed nothing; the rejection persisted byte-for-byte.
- **E5 — A perfect EDID timing can still be rejected by the encoder.** vc4's
  `unsupported_odd_h_timings` returns `MODE_H_ILLEGAL` for any odd horizontal timing value.
  Nothing in EDID tooling flags this; only `drm.debug` + the `Rejected mode … (H_ILLEGAL)`
  kernel line (and reading `vc4_hdmi.c` for the exact `rpi-6.18.y` branch) revealed it.
  One-pixel fix: sync width 45→46.
- **E6 — Reprobe triggers are finicky.** Writing `connected`/`disconnected` to sysfs
  connector `status` returns `EINVAL` to the writer yet *does* reprobe
  (`force updated … or reprobing` in dmesg) — useful, but easy to dismiss as “failed”.
  debugfs `force` rejects trailing newlines and only accepted `unspecified` here. Verify by
  dmesg/modes, not by writer exit status.
- **E7 — Toggling outputs off/on with custom modes crashed labwc.**
  `head_send_state: Assertion 'found' failed` after `--off` → `--on --custom-mode`;
  LightDM fell back to the greeter. Recovery: `systemctl restart lightdm` (autologin returns).
  Avoid off/on custom-mode dances; prefer `--scale`/`--transform`-only changes live.
- **E8 — kanshi syntax drift kills it silently.** This kanshi version requires the `mode`
  keyword (`output X mode 1080x2160@60Hz …`); the bare form exits at autostart with
  `unknown directive`, leaving scale at 1.0 with no visible error anywhere except its stderr.
  Test configs with a timed run before relying on autostart.
- **E9 — `pkill -f <pattern>` can kill your own SSH shell** when the pattern appears in the
  shell's own command line (it killed the remote shell and the panel's `lwrespawn` parent).
  Use PID variables (`KP=$(pgrep -x kanshi); kill $KP`) or the `[w]f-panel` bracket trick.
- **E10 — Unverified aim invalidates a click test.** The first scale-1 maximize test clicked
  the *Control Centre* titlebar (topmost window), not LXTerminal's button, and “proved”
  nothing. Always verify cursor position with `grim -c` immediately before click tests, and
  raise the target window first (`wlrctl toplevel focus <app-id>`).
- **E11 — Panel position vs output rotation compensation (previous session).** With output
  transform 180°, wf-panel-pi kept its taskbar at the same *physical* edge because the panel
  anchors in logical space and the output rotation flips it back. Flipping `position=top↔bottom`
  in `wf-panel-pi.ini` moved the bar in screenshots but not on the physical panel. Only the
  user's eyes on the panel settle orientation questions; screenshots alone misled twice.
- **E12 — `/tmp` does not survive reboot.** Helper scripts and EDID dumps in `/tmp` vanished
  between sessions. Keep durable artifacts in `$HOME` or the repo (this Pi4/ dir), not `/tmp`.
- **E13 — `grim` captures the logical framebuffer, not the physical panel.** Timing artifacts
  (jaggy/gap/wrap) and the true physical orientation under transform are invisible in captures.
  `grim -c` does include the cursor, which makes it the right tool for aim verification — but
  final display judgments need physical confirmation.

## Lessons learnt

- **L1 — Read the kernel's rejection reason before theorizing.** One `drm.debug` session turned
  “zero modes, unknown reason” into a literal `Rejected mode … (H_ILLEGAL)` line with the exact
  mode numbers. `dmesg | grep -E "Rejected|Cannot find"` is step one for any mode-list problem.
- **L2 — Driver `mode_valid` hooks are part of the EDID contract.** An EDID can be perfectly
  valid yet unusable on a given encoder (vc4 odd-horizontal rule). When a mode is rejected,
  read the *exact* driver's mode-valid code for the running kernel branch before editing EDID bytes.
- **L3 — `drm.edid_firmware` needs the file reachable at probe time.** For drivers probed from
  initramfs, ship the EDID via an initramfs hook and verify inside the image.
- **L4 — Verify embedded artifacts by extraction + hash.** `lsinitramfs | grep` proves presence,
  not content. `unmkinitramfs` + `md5sum` proved the right 128 bytes (and caught nothing —
  which is the point: evidence, not assumption).
- **L5 — Isolate input-path bugs with an independent client + a control.** `wlrctl` (same
  virtual-pointer protocol, different implementation) plus a known-working target (topbar
  volume button) split “Deskflow vs compositor” in minutes. Without the control, every result
  is ambiguous.
- **L6 — Verify aim before concluding clicks are broken.** `grim -c` fitted with the user's
  instructed aim (or wlrctl relative moves + capture) separates coordinate bugs from
  hit-test/delivery bugs. Here coordinates were correct at every single test.
- **L7 — Treat display scale as a test variable, not a constant.** 1.0 ✓, 1.5 ✓, 2.0 ✗ for
  labwc view hit-testing on this stack. Fractional scales are not interpolations of integer
  behavior; test the exact value you ship, at the exact transform you ship.
- **L8 — Persist deliberately, then reboot to prove it.** Live `wlr-randr` changes are
  session-only. The persistent chain is: EDID (firmware file + hook + rebuilt initramfs +
  cmdline) → kanshi profile (syntax-tested) → panel config → wallpaper configs. Cold-boot
  each layer; three reboots this session each caught a different layer failing (initramfs,
  kanshi syntax, scale).
- **L9 — `pkill` by PID variable, never by literal `-f` pattern in the same shell.** (E9)
- **L10 — Keep debug state on a leash.** `drm.debug=0x1e` floods dmesg with atomic-commit spam;
  it was turned back to 0 after diagnosis. Custom-mode toggles can crash the compositor (E7);
  prefer reversible, minimal live changes and confirm the session is healthy after each.
- **L11 — Separate co-occurring hardware noise from the bug at hand.** `throttled=0x50000`
  (under-voltage) fired throughout and can glitch HDMI, but every display symptom here tracked
  EDID/timing/scale variables perfectly with power state unchanged. Log it, fix it separately,
  don't let it muddy the variable isolation.

## Open items

- **PSU:** `throttled=0x50000` recurs (bits 16+18: under-voltage occurred). Replace/check the
  5 V 3 A supply and cable. Not yet addressed.
- **Scale 2.0 upstream bug:** exact faulty line in wlroots 0.19/labwc 0.9.7 not pinned; no
  upgrade attempted. If a future labwc/wlroots update claims a hit-test fix, retest scale 2.0
  with the `wlrctl` click protocol in §7 before switching back.
- **Scale 1.75:** untested; offered as a possible middle ground if 1.5 ever feels small.

## Files changed on the Pi (final state)

| Path | Change |
|---|---|
| `/lib/firmware/ltm-tv-fixed.edid` | Variant C EDID (128 B, md5 `e63d255b…`), backup of vA in `/tmp` (ephemeral) |
| `/etc/initramfs-tools/hooks/ltm-edid` | Copies the EDID into initramfs at build time (previous session) |
| `/boot/firmware/cmdline.txt` | `drm.edid_firmware=HDMI-A-2:ltm-tv-fixed.edid` appended (previous session) |
| `/boot/firmware/initramfs8`, `initramfs_2712` | Rebuilt with variant C embedded (verified by extraction) |
| `~/.config/kanshi/config` | `output HDMI-A-2 mode 1080x2160@60Hz scale 1.5 transform 180 position 0,0` |
| `~/.config/pcmanfm/default/desktop-items-{0,1}.conf`, `~/Pictures/black.png` | Pure-black wallpaper (previous session) |
| `~/.config/wf-panel-pi/wf-panel-pi.ini` | `position=top` (copied from system default, previous session) |
| apt | `edid-decode` installed (this session) |

## Files changed in this repo

Parent repo only (`xdgg-private`); both submodules (`__submodules__/xdgg` not checked out,
`_submodules/BetterDisplay.wiki` clean) were verified clean and left untouched:

- `Pi4/docs/plans/2026/12/25/2026-12-25-pi4-ltm-tv-hdmi-edid-scale-fix.md` — this log.
- `Pi4/README.md` — Pi4/ index.
- `Pi4/ltm-tv-fixed.edid` — copy of the deployed EDID.
- `Pi4/hdmi-*.png` — debug screenshots (key ones: `hdmi-coldboot.png` first clean cold boot,
  `hdmi-lxraised2.png` raised terminal, `hdmi-scale1b-max.png` scale-1 maximize proof,
  `hdmi-cursor-max.png` verified aim at scale 2, `hdmi-wlrctl-vol.png` working control click).
  The rest are intermediate aim/test captures from §7.
- `docs/important/pi4-ltm-tv-display-fix.md` — durable runbook.
- `README.md` — Pi 4 display bullets under “Remote Hosts and VNC”, “Docs → Important”, “Docs → Plans”.

Pre-existing dirty files in the parent working tree (`EinkFixer/flash-refresh-eink.swift`,
`Raycast/Scripts/refresh-eink.sh`) are **not** part of this session and were left untouched.

## Addendum (2026-12-25, later): artificial brightness

- **Ask:** change monitor brightness; Settings has no option.
- **Dead ends, each probed:** `/sys/class/backlight/` empty (no backlight device);
  DDC/CI absent — `ddcutil detect`: `This monitor does not support DDC/CI. (I2C slave
  address x37 is unresponsive.)`, and `getvcp 10` exceeded retries; software gamma
  impossible — labwc implements `zwlr_gamma_control_manager_v1` but `gammastep` reports
  `Zero outputs support gamma adjustment` (gamma size 0), corroborated at the DRM layer:
  `modetest -p -M vc4` shows no `GAMMA_LUT` property on any CRTC. True backlight
  brightness remains available only on the panel board's physical OSD buttons/IR.
- **Built instead:** `dimmer` (C, [dimmer.c](../../../../../src/dimmer.c) → `~/bin/dimmer` on the Pi,
  build sources in `~/dimmer-src/`): fullscreen black ARGB layer surface on the OVERLAY
  layer, alpha = (100−pct)%, **empty input region** (clicks pass through), cursor undimmed
  by design. Wrapped by `~/bin/bright <5-100|off>` ([bright](../../../../../scripts/bright); state in
  `~/.config/dimmer/brightness`, pidfile with a PID-reuse guard) and `~/bin/dimmer-start`
  ([dimmer-start](../../../../../scripts/dimmer-start)) in labwc autostart.
  Build: fetch `wlr-layer-shell-unstable-v1.xml` from wlroots (`master` branch; `main`
  404s), `wayland-scanner client-header` + `private-code` for it **and** for xdg-shell
  (`/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml`, needed for the
  `xdg_popup_interface` symbol), then
  `gcc -O2 -Wall -o ~/bin/dimmer dimmer.c wlr-layer-shell-unstable-v1-protocol.c xdg-shell-protocol.c $(pkg-config --cflags --libs wayland-client) -lm`.
  Two build fixes en route: glibc has no `<sys/memfd.h>` (`memfd_create` lives in
  `<sys/mman.h>` under `_GNU_SOURCE`); the generated private-code needs the xdg-shell
  translation unit linked in.
- **Verified:** `grim` A/B at 50% — terminal content mean luminance 39.70 → 22.55;
  cold-boot A/B on the same static desktop (seconds apart) 11.88 → 8.91, with the dimmer
  relaunched from autostart after reboot. Blending is linear-space, so perceived dimming
  is gentler than the nominal percent (whites at 50% ≈ 73% in sRGB terms) — set by eye.
- **Usage:** `bright 70` to set, `bright` to show, `bright off` for 100%. Captures:
  [hdmi-dim100.png](hdmi-dim100.png), [hdmi-dim50.png](hdmi-dim50.png),
  [hdmi-dim-boot50.png](hdmi-dim-boot50.png),
  [hdmi-dim-boot100.png](hdmi-dim-boot100.png).
- **Open:** preferred default level — the level prompt timed out unanswered; the interim
  level is the test value **50%** (saved in the state file), pending the user's pick.
- Packages left from probing the dead ends: `ddcutil` and `i2c-tools` kept on the Pi;
  `weston`, `gammastep`, and `libdrm-tests` removed after use.

## Addendum 2 (2026-12-25, later still): dock dimming, dock slider, dark theme

- **Ask:** dock not dimmed (volume popup was); add brightness slider in dock; dark theme.
- **Dock diagnosis — arrangement, not stacking:** dock strip luminance (top 0–48 px) was
  bit-identical at 100% vs 5% (alpha 242) for layer surfaces on TOP and OVERLAY in any
  creation order, and for a labwc layer-popup, while the mid-strip halved (overlay mapped).
  Cause: wf-panel-pi's exclusive zone shrinks the arranged rect of non-exclusive
  fullscreen surfaces to below the dock strip, so the dimmer never overlapped the dock.
  Fix: `zwlr_layer_surface_v1_set_exclusive_zone(ls, -1)`. (Stacking theories were chased
  first — panel restart, layer walks, wlroots/labwc source — and `WLR_SCENE_DISABLE_DIRECT_SCANOUT`
  was tried and removed: debugfs showed only primary + hardware-cursor planes active.)
- **Final dimmer:** [dimmer-popup.c](../../../../../src/dimmer-popup.c) — invisible BOTTOM-layer
  anchor with exclusive_zone -1 plus a fullscreen xdg_popup (NULL parent, reparented via
  `zwlr_layer_surface_v1_get_popup`; labwc promotes layer popups to its top popup tree only
  for BACKGROUND/BOTTOM parents). Popup recreated on `popup_done`. Plain
  [dimmer.c](../../../../../src/dimmer.c) kept as fallback (also exclusive_zone -1). `bright`
  now drives dimmer-popup. Two protocol hoops en route: wlroots rejects assigning both
  xdg_surface and layer roles to one wl_surface in either order, and the popup must ack
  its xdg_surface configure before first commit (`xdg_popup.configure` carries no serial).
- **Verified:** strip 218.73 → 108.92 at 50% ([hdmi-dim-popup50.png](hdmi-dim-popup50.png));
  desktop clicks caused no dismissals (log empty); autostart path simulated
  (kill + `dimmer-start` → relaunched at 50%).
- **Dock slider:** sun launchbar button ([bright.desktop](../../../../../config/bright.desktop) in
  `~/.local/share/applications`, `bright` appended to `launchers` in wf-panel-pi.ini, panel
  restarted via lwrespawn) → [bright-slider](../../../../../scripts/bright-slider) GTK popup
  (scale 5–100, 150 ms debounce → `bright`). Window opening verified
  ([hdmi-slider-open2.png](hdmi-slider-open2.png)); apply wiring verified
  programmatically (offscreen scale set to 80 → recording fake `bright` logged `80`).
  A live GUI click-through test was defeated by the user's own active session covering the
  slider window; the dock-button click itself is user-verified. Bug fixed en route:
  `Gtk.VERTICAL` → `Gtk.Orientation.VERTICAL`.
- **Dark theme:** `gsettings` GTK theme `Adwaita-dark` + color-scheme `prefer-dark`
  (live-applied to dock/apps, [hdmi-theme1-gtkdark.png](hdmi-theme1-gtkdark.png))
  and [labwc-themerc](../../../../../config/labwc-themerc) → `~/.config/labwc/themerc`, applied live
  with `LABWC_PID=$(pgrep -x labwc) labwc --reconfigure` (bare `labwc --reconfigure` fails
  with `LABWC_PID not set` outside the session) — dark titlebar in
  [hdmi-theme2-labwcdark.png](hdmi-theme2-labwcdark.png).
- **Lesson:** when a fullscreen overlay "doesn't cover" an edge strip, suspect
  exclusive-zone arrangement before stacking order; a strip-luminance A/B at alpha 242
  separates the two in a single capture.
