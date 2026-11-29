# Fedora RPM 1.0.0

This package builds only the executable and its two renamed private libraries.
Never use the unrestricted upstream CMake install. No upstream plugin, service,
KCM, global shortcut registration, translation or update script is shipped.
External Dolphin VCS plugins are disabled in this build pending ABI testing.
Other system KDE plugins/resources remain available. Translation coverage and
service-menu installation need verification when Dolphin is absent.

Install prerequisites with `sudo dnf builddep dolphin` and
`sudo dnf install rpm-build cmake ninja-build gcc-c++ desktop-file-utils binutils`.
Review the transaction. Commit the packaging patch and run
`bash packaging/rpm/build.sh`. This is a local Fedora packaging recipe, not a complete Fedora spec
for a clean buildroot; explicit dependency and license audits remain pending.

Inspect `rpm -qpl` and `rpm -qpR` before installing the binary RPM. Do not install
an SRPM or debuginfo package as the application. Close both file managers and
back up ~/.local/share/neodolphin/profile. Install the binary RPM with DNF.
Run `bash packaging/rpm/migrate-preview.sh` to move the old user launcher and
.desktop to a backup, so they no longer shadow the RPM. The profile and MIME
associations are not modified. The desktop ID remains unchanged. Test using
`/usr/bin/neodolphin`, `xdg-open "$HOME"` and `kioclient exec "$HOME"`.

Before removal, select another default file manager in KDE settings if needed.
`sudo dnf remove neodolphin` does not delete user profiles. Restore the saved
preview registration manually if desired. The original Dolphin is not a package
conflict or replacement. Check `rpm -V dolphin` before and after installation.
