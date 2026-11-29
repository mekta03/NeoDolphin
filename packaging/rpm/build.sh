#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
[[ $EUID != 0 ]] || { echo 'Build without sudo.' >&2; exit 1; }
cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
[[ -z $(git status --porcelain --untracked-files=normal) ]] || { echo 'Commit intended source changes before building.' >&2; exit 1; }
command -v rpmbuild >/dev/null
out=$(realpath -m "${1:-$HOME/rpmbuild-neodolphin}")
mkdir -p "$out"/{BUILD,BUILDROOT,RPMS,SOURCES,SPECS,SRPMS}
git archive --format=tar --prefix=neodolphin-1.0.0/ HEAD | gzip -n > "$out/SOURCES/neodolphin-1.0.0.tar.gz"
cp packaging/rpm/neodolphin.spec "$out/SPECS/"
rpmbuild -ba --define "_topdir $out" "$out/SPECS/neodolphin.spec"
printf 'RPM and source RPM: %s/{RPMS,SRPMS}\n' "$out"
