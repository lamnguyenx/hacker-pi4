#!/bin/sh
# Build ~/bin/dimmer and ~/bin/dimmer-popup from src/ (Debian/arm64 with
# gcc, libwayland-dev and wayland-protocols installed). Generated protocol
# headers/sources go to a temp dir; override output with OUT=/path.
set -eu
cd "$(dirname "$0")/.."
OUT="${OUT:-$HOME/bin}"
mkdir -p "$OUT"
GEN=$(mktemp -d)
trap 'rm -rf "$GEN"' EXIT
WLR=src/protocol/wlr-layer-shell-unstable-v1.xml
XDG=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
VP=/usr/share/wayland-protocols/stable/viewporter/viewporter.xml
wayland-scanner client-header "$WLR" "$GEN/wlr-layer-shell-unstable-v1-client-protocol.h"
wayland-scanner private-code "$WLR" "$GEN/wlr-layer-shell-unstable-v1-protocol.c"
wayland-scanner client-header "$XDG" "$GEN/xdg-shell-client-protocol.h"
wayland-scanner private-code "$XDG" "$GEN/xdg-shell-protocol.c"
wayland-scanner client-header "$VP" "$GEN/viewport-client-protocol.h"
wayland-scanner private-code "$VP" "$GEN/viewport-protocol.c"
CFLAGS="$(pkg-config --cflags wayland-client)"
LIBS="$(pkg-config --libs wayland-client)"
gcc -O2 -Wall -I"$GEN" -o "$OUT/dimmer" src/dimmer.c \
    "$GEN/wlr-layer-shell-unstable-v1-protocol.c" "$GEN/xdg-shell-protocol.c" \
    $CFLAGS $LIBS -lm
gcc -O2 -Wall -I"$GEN" -o "$OUT/dimmer-popup" src/dimmer-popup.c \
    "$GEN/wlr-layer-shell-unstable-v1-protocol.c" "$GEN/xdg-shell-protocol.c" \
    "$GEN/viewport-protocol.c" $CFLAGS $LIBS -lm
echo "built: $OUT/dimmer $OUT/dimmer-popup"
