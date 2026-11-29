# NeoDolphin

![NeoDolphin icon](src/icons/local.neodolphin.dolphin.svg)

![Release](https://img.shields.io/badge/release-1.0.0-blue) [![Built with ChatGPT](https://img.shields.io/badge/Built%20with-ChatGPT-10a37f)](https://chatgpt.com/) ![Platform](https://img.shields.io/badge/platform-Fedora%2044%20%7C%20x86__64-blue)

An independent, workspace-oriented fork of [KDE Dolphin](https://invent.kde.org/system/dolphin), based on Dolphin 26.08.3. Designed for users who work with many directories and projects.

[Русский](README.ru.md) · [Build and installation](BUILD.md) · [Changelog](CHANGELOG.md) · [Contributing](CONTRIBUTING.md) · [Roadmap](ROADMAP.md)

## Visual overview

![NeoDolphin — main interface](docs/showcase/main-interface.png)

*Promotional illustrations adapted from real NeoDolphin screenshots; the interface and sample file names have been edited for presentation.*

<details>
<summary>More illustrations</summary>

![NeoDolphin — workspaces and locked tabs](docs/showcase/workspace-showcase.png)

![NeoDolphin — Places sidebar](docs/showcase/places-sidebar.png)

![NeoDolphin — human–AI collaboration](docs/showcase/human-ai-collaboration.png)

</details>

## Features

- Vertical tabs, adjustable width and optional reuse of an existing directory tab.
- Persistent workspaces with individual icons and colors, graphical overview and global tab search.
- Tab groups with colors, icons, ordering and collapse/expand; pinned tabs and optional address locking.
- Move tabs between groups and workspaces; Ctrl-drag for organizational moves in the vertical sidebar.
- Compact Places rail with a configurable overlay, without shifting the file view.
- Workspace import/export and daily session backups.
- Separate launcher, configuration profile and D-Bus namespace; optional default directory handler.

## Release 1.0.0

The first release targets Fedora 44 KDE Plasma (x86_64). The maintainer has built and installed the final RPM and verified package integrity alongside the original Dolphin. The NeoDolphin regression tests passed during release preparation. Other distributions, installations without Dolphin and the full upstream test suite have not been validated. External Dolphin VCS plugins and upstream translation/service integration are not included in this standalone package. See [RPM build notes](packaging/rpm/README.md).

## Quick start

Once published, download the Fedora RPM from [Releases](https://github.com/mekta03/NeoDolphin/releases).

```bash
sudo dnf install ./neodolphin-1.0.0-1.fc44.x86_64.rpm
neodolphin
```

For the standalone package, follow [RPM build notes](packaging/rpm/README.md) and launch `/usr/bin/neodolphin`. For source builds see [BUILD.md](BUILD.md); its preview installer is legacy and may reject newer version strings. Never run the upstream full CMake install target.

## Human–AI collaboration

NeoDolphin was developed through close collaboration between [mekta03](https://github.com/mekta03) and [ChatGPT by OpenAI](https://chatgpt.com/).

- **mekta03 — project creator and maintainer:** concept, product direction, design decisions, hands-on integration and testing, and release management.
- **ChatGPT — AI development assistance:** architecture, code generation, debugging, regression tests, performance analysis, documentation and RPM packaging, under human direction and review.

The project builds on the work of KDE Dolphin contributors, whose original authorship and licenses are retained. AI assistance is acknowledged as such, not as legal authorship or an endorsement by OpenAI. NeoDolphin is not an official KDE or OpenAI product.

**Built by a human, with AI, for humans.**

See [AUTHORS.md](AUTHORS.md) for attribution.

## License and attribution

NeoDolphin builds on the work of KDE Dolphin contributors. The core is GPL-2.0-or-later; individual files retain their original licenses and notices. See [COPYING](COPYING), [LICENSES](LICENSES/), [REUSE.toml](REUSE.toml) and [license review notes](docs/LICENSING.md). The [original README](docs/UPSTREAM-README.md) is preserved. NeoDolphin is independent and is not an official KDE product. Please report fork-specific issues to the NeoDolphin repository once published, not to KDE.
