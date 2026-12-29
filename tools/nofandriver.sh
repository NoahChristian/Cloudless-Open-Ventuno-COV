#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
# One start without Linux's fan driver, to see the microcontroller run the fan.
#   sudo bash nofandriver.sh        add the extra start entry, choose it for the next start only, shut down
#   sudo bash nofandriver.sh undo   remove the extra entry and restart normally
# After the start, `cov board` shows the fan at 0, and at 20% after 5 minutes.
# G and DRY=1 are for trying it on a copy of the menu.
set -eu
G=${G:-/boot/grub}; DRY=${DRY:-}; MARK="# cov fan test"
[ -n "$DRY" ] || [ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
C=$G/custom.cfg
if [ "${1:-}" = undo ]; then
    if [ -f "$C" ] && head -1 "$C" | grep -qx "$MARK"; then rm "$C"; fi
    grub-editenv "$G/grubenv" unset next_entry
    [ ! -e "$C" ] && echo "extra start entry removed; restarting normally"
    sync; [ -n "$DRY" ] || systemctl reboot; exit 0
fi
[ ! -e "$C" ] || { echo "$C already exists; nothing changed"; exit 1; }
grep -q 'custom.cfg' "$G/grub.cfg" || { echo "this menu does not read custom.cfg; nothing changed"; exit 1; }
T=$(mktemp); trap 'rm -f "$T"' EXIT
{ echo "$MARK"
  awk '
    /^menuentry / && !n++ {print "menuentry \"Fan test: no fan driver\" --id covfantest {"; on=1; next}
    on && /^[ \t]*linux[ \t]/ {print $0 " initcall_blacklist=emc2305_init"; next}
    on {print} on && /^}/ {exit}' "$G/grub.cfg"; } > "$T"
[ "$(grep -c 'initcall_blacklist=emc2305_init' "$T")" = 1 ] && [ "$(grep -c '^[[:space:]]*initrd' "$T")" = 1 ] \
    && [ "$(tail -1 "$T")" = "}" ] && grub-script-check "$T" || { echo "could not copy the normal entry; nothing changed"; exit 1; }
install -m 600 "$T" "$C"
grub-editenv "$G/grubenv" set next_entry=covfantest
grub-editenv "$G/grubenv" list | grep -qx next_entry=covfantest || { rm "$C"; echo "could not choose the entry; undone"; exit 1; }
echo "Ready. Shutting down now. When the network drops, wait 20 seconds, unplug the"
echo "board, wait 10 seconds, and plug it back in. The next start only skips the fan driver."
sync; [ -n "$DRY" ] || systemctl poweroff
