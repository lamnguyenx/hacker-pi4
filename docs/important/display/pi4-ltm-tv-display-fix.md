# Pi 4 “ltm tv” display — EDID fix and scale rules

> **Summary:** The Pi 4 (`rpi4-sap`) portrait panel (`Litronic Inc ltm tv`, 1080×2160 on
> HDMI-A-2) has a broken EDID: zero usable kernel modes as shipped, and its only detailed
> timing is rejected by vc4 (`MODE_H_ILLEGAL`, odd `hsync_end=1195`). A corrected EDID
> (hsync width 45→46, everything else identical, 165.000 MHz) is applied via
> `drm.edid_firmware` **from the initramfs**, giving 1080×2160@60 at the panel's exact
> timing. Run it at **transform 180°, scale 1.5** (kanshi). **Never scale 2.0** on this
> stack (labwc 0.9.7 / wlroots 0.19): window clicks, drag, and maximize silently die at
> 2.0 while the dock keeps working. Scale 1.0 and 1.5 both work.
>
> Input on this machine is Deskflow only (no physical mouse/keyboard). Deskflow was
> exonerated in the click investigations — do not debug Deskflow first for display/click
> issues here; check scale and EDID state first.

**EDID and scale verified** 2026-12-25

**Brightness and tray verified** [2026-12-29 session log](../../plans/2026/12/29/2026-12-29-pi4-brightness-and-voltage-tray.md)

**Machines:** Pi 4 `rpi4-sap` (Debian 13 trixie, kernel `6.18.34+rpt-rpi-v8`)
**Session log:** [2026-12-25 Pi 4 ltm tv HDMI EDID + scale-2 click fix](../../plans/2026/12/25/2026-12-25-pi4-ltm-tv-hdmi-edid-scale-fix.md)

## Current state

| Item | Value |
|---|---|
| Output | `HDMI-A-2`, mode `1080x2160@60Hz`, driven clock **165000 kHz** |
| Transform / scale | `180` / `1.5` (kanshi profile; 2.0 is broken, see triage) |
| EDID override | `drm.edid_firmware=HDMI-A-2:ltm-tv-fixed.edid` (cmdline) + file in `/lib/firmware/` **and initramfs** |
| EDID md5 | `e63d255b0aa609ff12b801f0cf1df0c8` (128 B; repo copy: `config/ltm-tv-fixed.edid`) |
| Wallpaper | pure black (`~/Pictures/black.png`) |
| PSU | **open issue:** `vcgencmd get_throttled` → `0x50000` (under-voltage since boot recurs) |

## Key files on the Pi

| Path | Role |
|---|---|
| `/lib/firmware/ltm-tv-fixed.edid` | Corrected EDID (variant C) |
| `/etc/initramfs-tools/hooks/ltm-edid` | Copies the EDID into initramfs on rebuild |
| `/boot/firmware/cmdline.txt` | Carries `drm.edid_firmware=HDMI-A-2:ltm-tv-fixed.edid` |
| `~/.config/kanshi/config` | `output HDMI-A-2 mode 1080x2160@60Hz scale 1.5 transform 180 position 0,0` (note the `mode` keyword) |
| `~/.config/pcmanfm/default/desktop-items-{0,1}.conf` | Black wallpaper |
| `~/.config/wf-panel-pi/wf-panel-pi.ini` | `position=top` |
| `~/bin/bright`, `~/bin/dimmer-popup` | Artificial brightness: `bright <5-100\|off>` drives the popup-overlay dimmer (sources: `src/dimmer-popup.c`, fallback `src/dimmer.c`) |
| `~/bin/bright-slider`, `~/.local/share/applications/bright.desktop` | Dock brightness slider (launchbar sun button → GTK scale popup) |
| `~/.config/labwc/themerc` | Dark window decorations (with `Adwaita-dark` GTK theme + `prefer-dark`) |
| `~/.config/dimmer/brightness` | Saved level, reapplied at login via `~/bin/dimmer-start` in labwc autostart |

## Verify (from Mac, `ssh pi4`)

```sh
ssh pi4 'tr " " "\n" < /proc/cmdline | grep edid'                       # cmdline param present
ssh pi4 'lsinitramfs /boot/firmware/initramfs8 | grep ltm'             # EDID inside initramfs
ssh pi4 'sudo md5sum /sys/class/drm/card1-HDMI-A-2/edid'               # == e63d255b… after boot
ssh pi4 'cat /sys/class/drm/card1-HDMI-A-2/modes'                      # 1080x2160 (not empty)
ssh pi4 'sudo cat /sys/kernel/debug/dri/1/state | grep -A0 "165000"'   # driven clock exact
ssh pi4 'WAYLAND_DISPLAY=/run/user/1000/wayland-0 wlr-randr'           # preferred/current, 180, 1.5
ssh pi4 'ps aux | grep "[k]anshi"'                                     # kanshi alive
ssh pi4 'vcgencmd get_throttled'                                       # PSU watch (0x50000 records earlier events)
```

Full cold-boot check: `ssh pi4 'sudo systemctl reboot'`, wait ~1 min, confirm the desktop is
up with no manual `wlr-randr` steps, then eyeball the physical panel (screenshots do not show
timing artifacts or true orientation).

## Artificial brightness (`bright`)

There is **no hardware or gamma brightness path** on this panel (verified 2026-12-25): no
backlight sysfs device, DDC/CI slave `x37` unresponsive (`ddcutil detect`), and vc4 exposes
no `GAMMA_LUT` (Wayland gamma size 0), so Settings/`gammastep` have nothing to drive.
Brightness is faked with a black alpha overlay (`~/bin/dimmer-popup`: a fullscreen
xdg_popup of an invisible BOTTOM-layer anchor, empty input region — clicks pass through,
cursor stays full-bright). Two details make the dock dim too: the anchor needs
`set_exclusive_zone(-1)` (otherwise wf-panel-pi's exclusive zone shrinks the arranged
rect to below the dock strip — the real reason the dock stayed bright in early tests),
and labwc only promotes layer popups into its top tree for BACKGROUND/BOTTOM anchors.

```sh
ssh pi4 '~/bin/bright 70'   # set level (5-100)
ssh pi4 '~/bin/bright'      # show current level
ssh pi4 '~/bin/bright off'  # back to 100%
```

The saved level (`~/.config/dimmer/brightness`) reapplies at every login. Blending is
linear-space, so whites at "50%" land near 73% — judge by eye, not by the number.
True backlight brightness is only on the panel board's physical OSD buttons/IR.

Click the sun twice to open and raise one slider. Close it with Escape or the window
close button, then reopen it. To test the launcher from a terminal in the Pi desktop,
run `gio launch ~/.local/share/applications/bright.desktop`. Check `wlrctl toplevel list`
for one Brightness window and `pgrep -af '^python3 .*bin/bright-slider$'` for one
process while open and none after closing. The current slider ignores old `slider.pid` files.

### Interactive Bash shortcut

After `ssh pi4e`, use `brightness`, `brightness 70`, or `brightness off`. Both SSH aliases
reach the same Pi. The installer leaves `~/.bashrc` alone. If `type brightness` reports
a missing function, add this definition to that file and run `source ~/.bashrc`.

```bash
brightness() {
    "$HOME/bin/bright" "$@"
}
```

For non-interactive SSH commands, use `~/bin/bright` directly as shown above.

## Low-voltage taskbar icon

The yellow lightning bolt follows the live alarm. Check these from a Pi shell.

```sh
for sensor in /sys/class/hwmon/hwmon*; do
    if [ "$(cat "$sensor/name")" = rpi_volt ]; then
        cat "$sensor/in0_lcrit_alarm"
    fi
done
pgrep -af 'python3 .*bin/voltage-tray'
grep '^widgets_right=' ~/.config/wf-panel-pi/wf-panel-pi.ini
grep -F 'voltage-tray' ~/.config/labwc/autostart
```

- **0** means the monitor should run alone. Allow a polling interval of about one second for the bolt to clear. A historical `0x50000` can persist after recovery.
- **1** means the monitor should also have a `--icon` child. Check the power supply and cable if this recurs.
- **No reading** means the sensor needs investigation. The monitor requires `rpi_volt` at startup and retains its last state on read errors.

For repeated popups, check that the panel has `tray` and the old `power` widget is absent.
For a missing indicator, check that `gir1.2-ayatanaappindicator3-0.1` is installed and
labwc autostart includes `~/bin/voltage-tray &` once. Log out and back in after installing.
A stuck bolt with a normal reading can indicate an old monitor. This panel keeps
Passive indicators visible, so the current monitor exits the icon child on recovery.

## Desktop theme

Dark theme: `gsettings` GTK theme `Adwaita-dark` +
color-scheme `prefer-dark`, plus the labwc `themerc` above (apply live with
`LABWC_PID=$(pgrep -x labwc) labwc --reconfigure`).

## If the display breaks again — triage order

1. **No picture / output disabled:** check connector + modes
   (`cat /sys/class/drm/card1-HDMI-A-2/{status,modes}`). Empty modes →
   `sudo dmesg | grep -E "Rejected|Cannot find any crtc|Direct firmware"` with
   `echo 0x1e | sudo tee /sys/module/drm/parameters/debug` temporarily on (remember to reset to 0).
   A `Rejected mode … (H_ILLEGAL)` line means the EDID reverted — check the initramfs copy (above).
2. **Picture up but clicks/drag dead below the dock:** check scale first
   (`wlr-randr`): anything at **2.0** is the known labwc hit-test bug. Set 1.5 via kanshi config.
   Dock-only working + dead windows is the signature — do not debug Deskflow first.
3. **Scale/rotation wrong after boot:** kanshi probably died on its config. Check
   `ps aux | grep kanshi`, `~/.config/kanshi/config` syntax (needs the `mode` keyword), and
   run `timeout 4 kanshi` with `WAYLAND_DISPLAY=/run/user/1000/wayland-0` to see parse errors.
4. **Testing EDID variants live (no reboot):** write to
   `/sys/kernel/debug/dri/1/HDMI-A-2/edid_override`, then trigger a reprobe with a sysfs
   `status` write (it returns `EINVAL` yet reprobes — judge by `modes`/dmesg, not exit code).
5. **Independent pointer tests:** `wlrctl pointer move/click` injects through the same
   virtual-pointer protocol as Deskflow; `grim -c` captures the cursor for aim verification.
   Always include a known-working control click (e.g. topbar volume icon).

## Related

- [README.md](../../../README.md) — repo front door: layout, quickstart, docs index.
- [NUC ↔ Pi 4 direct Ethernet](../network/nuc-pi4-direct-ethernet.md) — networking to reach this Pi.
