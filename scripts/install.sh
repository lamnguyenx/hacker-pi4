#!/bin/sh
# Deploy hacker-pi4 onto the Pi itself (run from the repo root on the Pi):
# binaries to ~/bin, configs to ~/.config / ~/.local/share, autostart and
# dock-button wiring. Idempotent.
set -eu
cd "$(dirname "$0")/.."
mkdir -p ~/bin ~/.config/labwc ~/.config/kanshi ~/.config/wf-panel-pi \
    ~/.config/dimmer ~/.local/share/applications
scripts/build-dimmer.sh
scripts/install-fonts.sh
python3 -c 'import gi; gi.require_version("AyatanaAppIndicator3", "0.1")' 2>/dev/null ||
    sudo apt-get install -y gir1.2-ayatanaappindicator3-0.1
for s in bright dimmer-start bright-slider voltage-tray; do
    cp "scripts/$s" ~/bin/
    chmod +x ~/bin/$s
done
cp config/labwc-themerc ~/.config/labwc/themerc
cp config/bright.desktop ~/.local/share/applications/bright.desktop
[ -f ~/.config/kanshi/config ] || cp config/kanshi-config ~/.config/kanshi/config
[ -f ~/.config/wf-panel-pi/wf-panel-pi.ini ] || \
    cp config/wf-panel-pi.ini ~/.config/wf-panel-pi/wf-panel-pi.ini
grep -qx '~/bin/dimmer-start' ~/.config/labwc/autostart 2>/dev/null || \
    echo '~/bin/dimmer-start' >> ~/.config/labwc/autostart
grep -qxF '~/bin/voltage-tray &' ~/.config/labwc/autostart ||
    echo '~/bin/voltage-tray &' >> ~/.config/labwc/autostart
sed -i '/^widgets_right=/ { s/\<power\> *//g; /\<tray\>/! s/=/=tray /; }' ~/.config/wf-panel-pi/wf-panel-pi.ini
sed -i '/^launchers=/ { /bright/! s/$/ bright/ }' ~/.config/wf-panel-pi/wf-panel-pi.ini
echo "Installed. Restart the panel (killall wf-panel-pi) for the dock button,"
echo "then reboot to verify end-to-end (see README Quickstart)."
