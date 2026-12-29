# Pi 4 brightness launcher and low-voltage indicator

On 2026-12-29 we repaired the sun button on `rpi4-sap`, replaced recurring low-voltage popups with a temporary taskbar icon, and added an interactive Bash shortcut. See the [display runbook](../../../../important/display/pi4-ltm-tv-display-fix.md) for operating instructions.

## Why the sun button stopped responding

Three old `bright-slider` processes were running, but labwc listed only one Brightness window. Closing a window removed the PID file without ending `Gtk.main()`. When the file pointed to a live process, another click exited immediately without raising its window.

We stopped the old instances and switched `scripts/bright-slider` to a single `Gtk.Application`. Another launch presents the existing window. Closing the last window exits the application and flushes any pending change from the 150 ms debounce. Escape now uses `Gdk.KEY_Escape`. The overlay and saved brightness format stayed unchanged.

**Trial.** The Pi lacked `gtk-launch`, so we launched the installed desktop entry with `gio launch` and inspected windows with `wlrctl`. Two launches produced one window with the same PID. Closing it ended the process. Reopening created a new PID.

**Lesson.** Test the second click and a full close/reopen cycle. A live PID alone says little about whether a user can reach the window.

## Why the lightning bolt stayed visible

The panel's built-in `power` widget issued the popup. The Pi reported `throttled=0x50000` while its live `rpi_volt` alarm read zero. Using the historical flags would leave a warning on screen after recovery.

We removed `power` from the panel layout, retained `tray`, installed the Ayatana GTK 3 indicator bindings, and added `~/bin/voltage-tray &` to labwc autostart. The installer applies the same change to an existing right-hand widget list. This replaces the entire power widget, including its Power Information menu. Other panel notifications remain enabled.

1. **First attempt.** Poll `in0_lcrit_alarm` every second and switch one indicator between Active and Passive. We initially misread the taskbar capture as a successful recovery. The live alarm was zero and D-Bus reported Passive, yet the yellow bolt remained visible. Stopping the indicator removed it.
2. **Working approach.** Keep the monitor running and launch an indicator child only during an alarm. Recovery closes its input pipe. The child exits and the tray removes the item. A sensor read error preserves the previous state until a successful sample.
3. **Retest.** A simulated alarm on the Pi returned one for three seconds and then zero. Taskbar captures showed the bolt appear and disappear. With the real sensor back in use, the monitor was running, the alarm read zero, and the watcher listed zero registered items.

**Lesson.** Check what the actual panel draws in both states. The indicator's reported status was insufficient on this panel. The test used simulated readings and left the power supply untouched. The underlying voltage drops remain a hardware issue.

## Shell shortcut and deployment scope

`ssh pi4e` reached the same host and account as `ssh pi4`. We added `brightness` directly to that user's `~/.bashrc` to forward all arguments to `~/bin/bright`. Bash syntax passed. A fresh interactive shell found the function, reported 87%, rejected 101 with exit status 2, and still reported 87%. The installer leaves this personal shortcut unmanaged.

We deployed the scripts and desktop configuration directly, restarted the panel and started the monitor in the running session. We checked installer shell syntax. A fresh install and a reboot were outside the live checks. The installed Ayatana library also emitted a deprecation warning, although the icon worked in the panel.
