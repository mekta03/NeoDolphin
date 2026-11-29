#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# NeoDolphin 0.9.1-preview: user-level registration only. No system installs.
set -euo pipefail
umask 077
[[ $EUID != 0 ]] || { echo 'Do not run with sudo.' >&2; exit 1; }
root="$HOME/.local/share/neodolphin"
profile="$root/profile"
launcher="$HOME/.local/bin/neodolphin"
desktop_id=local.neodolphin.dolphin.desktop
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
previous="$root/previous-directory-handler"
mkdir -p "$root"
case "${1:-help}" in
install)
    source_dir="${2:-$HOME/Projects/dolphin-custom}"
    binary="$(realpath "$source_dir/build/bin/dolphin")"
    [[ -x "$binary" ]] || { echo 'Build NeoDolphin before installing.' >&2; exit 1; }
    icon_source="$source_dir/src/icons/local.neodolphin.dolphin.svg"
    [[ -s "$icon_source" ]] || { echo 'Branding icon missing; apply 0.9.1 patch first.' >&2; exit 1; }
    icon="$root/local.neodolphin.dolphin.svg"
    # Do not migrate a live profile. User must close the old experimental window first.
    old="$HOME/.local/dolphin-custom-test"
    if [[ ! -e "$profile" ]]; then
        temp="$(mktemp -d "$root/profile-migration.XXXXXXXX")"
        trap 'rm -rf -- "$temp"' EXIT
        for part in config data cache state; do mkdir -p "$temp/$part"; done
        for part in config data state; do
            if [[ -d "$old/$part" ]]; then cp -a "$old/$part/." "$temp/$part/"; fi
        done
        mv -T "$temp" "$profile"
        trap - EXIT
    fi
    mkdir -p "$profile"/{config,data,cache,state}
    version="$(env QT_QPA_PLATFORM=offscreen XDG_CONFIG_HOME="$profile/config" XDG_DATA_HOME="$profile/data" XDG_CACHE_HOME="$profile/cache" XDG_STATE_HOME="$profile/state" "$binary" --version)"
    [[ "$version" == *NeoDolphin* ]] || { echo "Wrong binary: $version" >&2; exit 1; }
    command -v kwriteconfig6 >/dev/null
    if [[ ! -e "$launcher" ]]; then
        kwriteconfig6 --file "$profile/config/dolphinrc" --group General --key OpenExternallyCalledFolderInNewTab true
    fi
    mkdir -p "$HOME/.local/bin" "$apps"
    # Only our own names are used. Refuse to overwrite an unrelated launcher.
    if [[ -e "$launcher" ]] && ! grep -q '^# NeoDolphin managed launcher$' "$launcher"; then
        echo "Unrelated file exists: $launcher" >&2; exit 1
    fi
    tmp="$(mktemp "$HOME/.local/bin/.neodolphin.XXXXXXXX")"
    {
        printf '#!/usr/bin/env bash\n# NeoDolphin managed launcher\nset -euo pipefail\n'
        printf 'profile=%q\nbinary=%q\n' "$profile" "$binary"
        printf 'export NEODOLPHIN_LAUNCHER=%q\n' "$launcher"
        cat <<'EOF'
export XDG_CONFIG_HOME="$profile/config"
export XDG_DATA_HOME="$profile/data"
export XDG_CACHE_HOME="$profile/cache"
export XDG_STATE_HOME="$profile/state"
exec "$binary" "$@"
EOF
    } > "$tmp"
    chmod 700 "$tmp"
    mv -fT "$tmp" "$launcher"
    # Desktop Entry Exec syntax: reject characters needing extra escaping rather than guessing.
    case "$launcher" in *'"'*|*'\'*|*'$'*|*'`'*|*'%'*|*$'\n'*) echo 'Unsupported special character in HOME.' >&2; exit 1;; esac
    install -m 644 -- "$icon_source" "$icon"
    tmp="$(mktemp "$apps/.neodolphin.XXXXXXXX.desktop")"
    cat > "$tmp" <<EOF
[Desktop Entry]
Type=Application
Name=NeoDolphin
GenericName=File Manager
GenericName[ru]=Файловый менеджер
Comment=Independent Dolphin-based file manager (preview)
Exec="$launcher" %U
Icon=$icon
Terminal=false
DBusActivatable=false
StartupNotify=true
Categories=Qt;KDE;System;FileManager;
MimeType=inode/directory;
X-NeoDolphin-Managed=true
EOF
    if command -v desktop-file-validate >/dev/null; then desktop-file-validate "$tmp"; fi
    if [[ -e "$apps/$desktop_id" ]] && ! grep -qx 'X-NeoDolphin-Managed=true' "$apps/$desktop_id"; then
        rm -f "$tmp"; echo "Unrelated desktop entry exists: $apps/$desktop_id" >&2; exit 1
    fi
    chmod 644 "$tmp"
    mv -fT "$tmp" "$apps/$desktop_id"
    if command -v update-desktop-database >/dev/null; then update-desktop-database "$apps"; fi
    if command -v kbuildsycoca6 >/dev/null; then kbuildsycoca6; fi
    printf 'Installed: %s\nProfile: %s\nLaunch: %s\n' "$version" "$profile" "$launcher"
    ;;
default)
    [[ -x "$launcher" && -f "$apps/$desktop_id" ]] || { echo 'Run install first.' >&2; exit 1; }
    current="$(xdg-mime query default inode/directory)"
    if [[ "$current" != "$desktop_id" ]]; then printf '%s\n' "$current" > "$previous"; fi
    xdg-mime default "$desktop_id" inode/directory
    actual="$(xdg-mime query default inode/directory)"
    printf 'Directory handler: %s\n' "$actual"
    [[ "$actual" == "$desktop_id" ]] || { echo 'Default was not changed; check KDE settings.' >&2; exit 1; }
    ;;
restore-default)
    current="$(xdg-mime query default inode/directory)"
    if [[ "$current" != "$desktop_id" ]]; then echo "Current handler is $current; leaving it unchanged."; exit 0; fi
    prior=''
    if [[ -f "$previous" ]]; then IFS= read -r prior < "$previous" || true; fi
    [[ -n "$prior" && "$prior" != "$desktop_id" ]] || prior=org.kde.dolphin.desktop
    xdg-mime default "$prior" inode/directory
    printf 'Directory handler: %s\n' "$(xdg-mime query default inode/directory)"
    ;;
status)
    printf 'Launcher: %s\nProfile: %s\nDesktop entry: %s\nDefault: %s\n' "$launcher" "$profile" "$apps/$desktop_id" "$(xdg-mime query default inode/directory)"
    ;;
*) printf 'Usage: %s {install [source-directory]|default|restore-default|status}\n' "$0";;
esac
