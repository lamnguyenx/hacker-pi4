#!/bin/sh
# Install fonts on the Pi and make them the defaults (run on the Pi):
#   Iosevka Light  -> default monospace (fontconfig + gsettings) and the
#                     Terminator [[default]] profile font (forced, not
#                     system-font following)
#   Roboto Condensed -> default UI font (fontconfig sans/sans-serif,
#                     gsettings interface font, GTK 3/4 settings.ini)
#   Noto Color Emoji -> color emoji fallback glyphs (Debian package
#                     fonts-noto-color-emoji via apt; Pango/VTE in
#                     Terminator falls back per-glyph, neither pinned
#                     font carries emoji)
# Downloads are version- and sha256-pinned; re-runs skip files that are
# already installed and still patch Terminator/GTK/gsettings.
# Upstream packs: Iosevka ships only all-weights zips, so the pinned
# unhinted TTF pack is downloaded once to a temp dir and only the six
# faces below are extracted into ~/.local/share/fonts/iosevka/.
set -eu
cd "$(dirname "$0")/.."

FONT_ROOT="$HOME/.local/share/fonts"
mkdir -p "$FONT_ROOT/iosevka" "$FONT_ROOT/roboto-condensed" \
    "$HOME/.config/fontconfig" "$HOME/.config/terminator" \
    "$HOME/.config/gtk-3.0" "$HOME/.config/gtk-4.0"

check_sha256() { # file expected_hex
    actual=$(sha256sum "$1" | awk '{print $1}')
    [ "$actual" = "$2" ] || { echo "sha256 mismatch: $1" >&2; exit 1; }
}

fetch() { # url dest
    echo "Downloading $2"
    curl -fL --retry 3 -o "$2" "$1"
}

# --- Iosevka 34.9.2 (SIL OFL 1.1), unhinted TTF pack -------------------------
IOSEVKA_VERSION=34.9.2
IOSEVKA_ZIP="PkgTTF-Unhinted-Iosevka-${IOSEVKA_VERSION}.zip"
IOSEVKA_SHA256=98d75a7d3587c6f981b999ed9229100babe102cb7917018963bca8aed567bbeb
IOSEVKA_FACES="Iosevka-Light.ttf Iosevka-LightItalic.ttf Iosevka-Regular.ttf
Iosevka-Italic.ttf Iosevka-Bold.ttf Iosevka-BoldItalic.ttf"

missing=""
for f in $IOSEVKA_FACES; do
    [ -f "$FONT_ROOT/iosevka/$f" ] || missing=1
done
if [ -n "$missing" ]; then
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT INT TERM
    fetch "https://github.com/be5invis/Iosevka/releases/download/v${IOSEVKA_VERSION}/${IOSEVKA_ZIP}" \
        "$tmp/$IOSEVKA_ZIP"
    check_sha256 "$tmp/$IOSEVKA_ZIP" "$IOSEVKA_SHA256"
    python3 - "$tmp/$IOSEVKA_ZIP" "$FONT_ROOT/iosevka" $IOSEVKA_FACES <<'EOF'
import os, sys, zipfile
zip_path, dest, wanted = sys.argv[1], sys.argv[2], set(sys.argv[3:])
with zipfile.ZipFile(zip_path) as z:
    found = set()
    for name in z.namelist():
        base = os.path.basename(name)
        if base in wanted:
            with open(os.path.join(dest, base), "wb") as out:
                out.write(z.read(name))
            found.add(base)
missing = wanted - found
if missing:
    sys.exit(f"Iosevka pack missing faces: {sorted(missing)}")
EOF
    rm -rf "$tmp"
    trap - EXIT INT TERM
fi

# --- Roboto Condensed (Apache 2.0), Google Fonts v31 static TTFs ------------
ROBOTO_BASE=https://fonts.gstatic.com/s/robotocondensed/v31
fetch_roboto() { # dest filename url-sha256-pair...
    dest=$1; url=$2; sha=$3
    if [ -f "$dest" ] && [ "$(sha256sum "$dest" | awk '{print $1}')" = "$sha" ]; then
        return 0
    fi
    fetch "$url" "$dest"
    check_sha256 "$dest" "$sha"
}
fetch_roboto "$FONT_ROOT/roboto-condensed/RobotoCondensed-Light.ttf" \
    "$ROBOTO_BASE/ieVo2ZhZI2eCN5jzbjEETS9weq8-_d6T_POl0fRJeyXsovBJ.ttf" \
    cb733f09c5ebb015ecc828d6fb8ff16b0e1ea6023186c0fdd2904788c6eda1aa
fetch_roboto "$FONT_ROOT/roboto-condensed/RobotoCondensed-Regular.ttf" \
    "$ROBOTO_BASE/ieVo2ZhZI2eCN5jzbjEETS9weq8-_d6T_POl0fRJeyWyovBJ.ttf" \
    ef9d48725ff2bd72cd569ca50555fb781f99cf8f3a88a3bb3c8a4c85fd574458
fetch_roboto "$FONT_ROOT/roboto-condensed/RobotoCondensed-Bold.ttf" \
    "$ROBOTO_BASE/ieVo2ZhZI2eCN5jzbjEETS9weq8-_d6T_POl0fRJeyVVpfBJ.ttf" \
    35140bfdde80295fbcd04dad086f51688abca96cb8c87529daf781c4462b6e33
fetch_roboto "$FONT_ROOT/roboto-condensed/RobotoCondensed-Italic.ttf" \
    "$ROBOTO_BASE/ieVW2ZhZI2eCN5jzbjEETS9weq8-19ehAyvMum7nfDB64RgK5Xk.ttf" \
    135aea79fc5725b1688f9ea6007666f0eb426231ead6a87e1573c5fc03874b38

# --- Color emoji fallback: Debian package fonts-noto-color-emoji ----------
# Unlike the two pinned fonts above this one IS packaged (trixie main,
# 2.051+), so apt is used instead of a vendored download. Best-effort:
# without root/passwordless sudo the rest of the install still succeeds
# and the summary at the end shows emoji missing.
if ! dpkg -s fonts-noto-color-emoji >/dev/null 2>&1 && \
   command -v apt-get >/dev/null 2>&1; then
    emoji_warn="fonts-noto-color-emoji not installed; emoji will show as tofu"
    if [ "$(id -u)" -eq 0 ]; then
        apt-get install -y fonts-noto-color-emoji || \
            echo "WARNING: $emoji_warn" >&2
    elif sudo -n true 2>/dev/null; then
        sudo -n apt-get install -y fonts-noto-color-emoji || \
            echo "WARNING: $emoji_warn" >&2
    else
        echo "WARNING: $emoji_warn (install with: sudo apt-get install -y fonts-noto-color-emoji)" >&2
    fi
fi

# --- fontconfig generics: monospace -> Iosevka, sans -> Roboto Condensed ---
cp config/fontconfig-fonts.conf "$HOME/.config/fontconfig/fonts.conf"
fc-cache -f

# --- Terminator: force Iosevka Light in the default profile -----------------
TERM_CONF="$HOME/.config/terminator/config"
[ -f "$TERM_CONF" ] || cp config/terminator-config "$TERM_CONF"
python3 - "$TERM_CONF" <<'EOF'
import sys
path = sys.argv[1]
lines = open(path).read().splitlines()
out, in_default, did_font, did_system = [], False, False, False
for line in lines:
    stripped = line.strip()
    if stripped == "[[default]]" and not did_font and not in_default:
        in_default = True
        out.append(line)
        continue
    if in_default and stripped.startswith("["):
        in_default = False
    if in_default and stripped.startswith("font ="):
        out.append("    font = Iosevka Light 14")
        did_font = True
        continue
    if in_default and stripped.startswith("use_system_font ="):
        out.append("    use_system_font = False")
        did_system = True
        continue
    out.append(line)
# Insert any missing keys right after the [[default]] header.
if not did_font or not did_system:
    for i, line in enumerate(out):
        if line.strip() == "[[default]]":
            keys = []
            if not did_font:
                keys.append("    font = Iosevka Light 14")
            if not did_system:
                keys.append("    use_system_font = False")
            out[i + 1:i + 1] = keys
            break
open(path, "w").write("\n".join(out) + "\n")
EOF

# --- GTK 3/4 UI font (wf-panel-pi is GTK 3) ----------------------------------
for gtk in 3.0 4.0; do
    python3 - "$HOME/.config/gtk-$gtk/settings.ini" <<'EOF'
import os, sys
path = sys.argv[1]
value = "gtk-font-name=Roboto Condensed 12"
lines = open(path).read().splitlines() if os.path.exists(path) else []
for i, line in enumerate(lines):
    if line.strip().startswith("gtk-font-name="):
        lines[i] = value
        break
else:
    for i, line in enumerate(lines):
        if line.strip() == "[Settings]":
            lines.insert(i + 1, value)
            break
    else:
        lines += ["[Settings]", value]
os.makedirs(os.path.dirname(path), exist_ok=True)
open(path, "w").write("\n".join(lines) + "\n")
EOF
done

# --- gsettings (GNOME/gtk apps read interface + monospace font from here) ---
if [ -S "/run/user/$(id -u)/bus" ]; then
    export DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u)/bus"
fi
if command -v gsettings >/dev/null 2>&1 && \
   gsettings get org.gnome.desktop.interface font-name >/dev/null 2>&1; then
    gsettings set org.gnome.desktop.interface font-name "Roboto Condensed 12"
    gsettings set org.gnome.desktop.interface monospace-font-name "Iosevka Light 11"
fi

echo "Fonts installed. Defaults now resolve to:"
echo "  monospace: $(fc-match monospace)"
echo "  sans-serif: $(fc-match sans-serif)"
if fc-list | grep -qi "noto color emoji"; then
    echo "  emoji: $(fc-match "Noto Color Emoji")"
else
    echo "  emoji: MISSING (install fonts-noto-color-emoji)"
fi
echo "Terminator picks up Iosevka Light on next launch; the panel follows"
echo "gsettings live. See README.md (Fonts)."
