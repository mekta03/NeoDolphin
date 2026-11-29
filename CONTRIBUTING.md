# Contributing

Keep changes small and reviewable. Preserve upstream KDE notices and per-file SPDX licenses. For fork-specific code use a license compatible with the surrounding code; do not relicense existing files. Add tests for workspace-state changes, and test GUI changes with disposable directories and a backed-up independent profile.

Include Fedora/Qt/KF6 versions, exact reproduction steps and expected versus observed behavior in bug reports. Remove paths, usernames, tokens, network locations and private session exports from logs. Do not submit confidential files.

Before submitting: run `git diff --check`, build, execute the workspace-state tests, and verify coexistence with system Dolphin. Prefer a separate commit for each logical change. Upstream bugs without NeoDolphin changes belong in KDE's issue tracker; fork-specific bugs belong in this project's tracker when available.
