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

## Release 1.0.0

First public release, targeted at Fedora 44 KDE Plasma. The RC1.2 standalone RPM and subsequent NeoDolphin regression tests were tested by the maintainer. Build and verify the final RPM before distribution. Other distributions, clean installations without Dolphin, and the full upstream test suite are not yet validated. External Dolphin VCS plugins and upstream translation/service integration are not included in this standalone package. See [RPM build notes](packaging/rpm/README.md).

## Quick start

For the standalone package, follow [RPM build notes](packaging/rpm/README.md) and launch `/usr/bin/neodolphin`. For source builds see [BUILD.md](BUILD.md); its preview installer is legacy and may reject newer version strings. Never run the upstream full CMake install target.

## License and attribution

NeoDolphin builds on the work of KDE Dolphin contributors. The core is GPL-2.0-or-later; individual files retain their original licenses and notices. See [COPYING](COPYING), [LICENSES](LICENSES/), [REUSE.toml](REUSE.toml) and [license review notes](docs/LICENSING.md). The [original README](docs/UPSTREAM-README.md) is preserved. NeoDolphin is independent and is not an official KDE product. Please report fork-specific issues to the NeoDolphin repository once published, not to KDE.
