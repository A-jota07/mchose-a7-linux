#!/usr/bin/env bash
set -e

RULE_SRC="$(dirname "$(readlink -f "$0")")/udev/99-mchose-mouse.rules"
RULE_DST="/etc/udev/rules.d/99-mchose-mouse.rules"

echo "Instalando regra udev para os mouses MCHOSE A7 V2 Ultra e Rapoo MT760..."
if [ "$EUID" -eq 0 ]; then
    cp "$RULE_SRC" "$RULE_DST"
    chmod 644 "$RULE_DST"
    udevadm control --reload-rules
    udevadm trigger --subsystem-match=hidraw --attr-match=idVendor=3837 || true
    udevadm trigger --subsystem-match=hidraw --attr-match=idVendor=24ae || udevadm trigger
    chmod 666 /dev/hidraw* 2>/dev/null || true
else
    if command -v pkexec >/dev/null 2>&1 && [ -n "$DISPLAY$WAYLAND_DISPLAY" ]; then
        pkexec sh -c "cp '$RULE_SRC' '$RULE_DST' && chmod 644 '$RULE_DST' && udevadm control --reload-rules && udevadm trigger"
    else
        sudo cp "$RULE_SRC" "$RULE_DST"
        sudo chmod 644 "$RULE_DST"
        sudo udevadm control --reload-rules
        sudo udevadm trigger
    fi
fi

echo "Permissões USB/HID configuradas com sucesso!"
