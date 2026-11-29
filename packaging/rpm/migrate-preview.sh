#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Explicit migration only, never run by the RPM transaction.
set -euo pipefail
umask 077
[[ $EUID != 0 ]] || exit 1
[[ -x /usr/bin/neodolphin && -f /usr/share/applications/local.neodolphin.dolphin.desktop ]] || { echo 'Install the RPM first.' >&2; exit 1; }
launcher="$HOME/.local/bin/neodolphin"
desktop="${XDG_DATA_HOME:-$HOME/.local/share}/applications/local.neodolphin.dolphin.desktop"
for f in "$launcher" "$desktop"; do
    [[ ! -L "$f" ]] || { echo "Refusing symlink: $f" >&2; exit 1; }
done
if [[ -e "$launcher" ]]; then grep -qx '# NeoDolphin managed launcher' "$launcher" || { echo 'Unmanaged launcher; stop.' >&2; exit 1; }; fi
if [[ -e "$desktop" ]]; then grep -qx 'X-NeoDolphin-Managed=true' "$desktop" || { echo 'Unmanaged desktop entry; stop.' >&2; exit 1; }; fi
root="$HOME/.local/share/neodolphin"
mkdir -p "$root"
backup=$(mktemp -d "$root/preview-registration.XXXXXXXX")
[[ ! -e "$launcher" ]] || mv -- "$launcher" "$backup/launcher"
[[ ! -e "$desktop" ]] || mv -- "$desktop" "$backup/desktop"
command -v kbuildsycoca6 >/dev/null && kbuildsycoca6 --noincremental || true
printf 'Old registration saved in %s\nProfile and MIME defaults unchanged.\n' "$backup"
