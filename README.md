# NeoDolphin

![NeoDolphin icon](src/icons/local.neodolphin.dolphin.svg)

An independent, workspace-oriented fork of [KDE Dolphin](https://invent.kde.org/system/dolphin), based on Dolphin 26.08.3. Designed for users who work with many directories and projects.

[Русский](README.ru.md) · [Build and installation](BUILD.md) · [Changelog](CHANGELOG.md) · [Contributing](CONTRIBUTING.md) · [Roadmap](ROADMAP.md)

## Features

- Vertical tabs, adjustable width and optional reuse of an existing directory tab.
- Persistent workspaces with individual icons and colors, graphical overview and global tab search.
- Tab groups with colors, icons, ordering and collapse/expand; pinned tabs and optional address locking.
- Move tabs between groups and workspaces; Ctrl-drag for organizational moves in the vertical sidebar.
- Compact Places rail with a configurable overlay, without shifting the file view.
- Workspace import/export and daily session backups.
- Separate launcher, configuration profile and D-Bus namespace; optional default directory handler.

## Preview status

Documentation milestone 0.9.4; the executable still reports 0.9.1-preview. This is not a stable release. Earlier builds have been exercised on Fedora 44 KDE, but the latest automated tests and full regression suite are not yet confirmed. No supported standalone RPM is available yet.

## Quick start

Follow [BUILD.md](BUILD.md). Run `scripts/install.sh install "$PWD"` from Bash only after a successful build. Launch with `~/.local/bin/neodolphin`. Never run the installer as root or use the upstream CMake install target to install this preview. Keep the source/build directory: the launcher references it.

## License and attribution

NeoDolphin builds on the work of KDE Dolphin contributors. The core is GPL-2.0-or-later; individual files retain their original licenses and notices. See [COPYING](COPYING), [LICENSES](LICENSES/), [REUSE.toml](REUSE.toml) and [license review notes](docs/LICENSING.md). The [original README](docs/UPSTREAM-README.md) is preserved. NeoDolphin is independent and is not an official KDE product. Please report fork-specific issues to the NeoDolphin repository once published, not to KDE.
