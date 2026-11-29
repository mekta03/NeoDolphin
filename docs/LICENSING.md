# Preliminary licensing review

The supplied Dolphin 26.08.3 source includes COPYING, COPYING.DOC, REUSE.toml and LICENSES/. Core files such as src/dolphintabwidget.cpp identify GPL-2.0-or-later. The source also contains other licenses (BSD, MIT, LGPL, CC0 and KDE license references); preserve their exact notices. Do not replace the license directory with one blanket license or attribute all upstream code to the fork.

The NeoDolphin workspace state helper and test module declare GPL-2.0-or-later; the new SVG declares CC0-1.0. This update retains the existing declarations. The new documentation and installer have intended license annotations; the actual maintainer must confirm copyright holder information before publication. The original README is retained separately with its existing KDE/CC0 annotation.

Before distributing source or binaries: verify all source-file notices and licensing metadata, record actual modifications and dates as required, provide exact corresponding source including build and packaging scripts under applicable GPL terms, retain copyright and license notices, and review third-party materials. Check the project name and branding separately: copyright licenses do not automatically grant trademark rights. Do not imply KDE endorsement. Run a REUSE lint check and review failures rather than treating the tool as legal certification.

This review is preliminary: it does not certify the full source tree or dependency/license compatibility, and it is not legal advice.
