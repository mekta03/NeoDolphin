# Build and installation (Fedora KDE)

Tested environment for earlier previews: Fedora 44 x86_64, KDE Frameworks 6.32, Qt 6.11.2, GCC 16.2. The upstream CMake minimums are Qt 6.4 and KF6/ECM 6.23; those minima have not been independently tested for the fork.

From the source root, using Bash:

```bash
sudo dnf builddep dolphin
sudo dnf install cmake ninja-build gcc-c++
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local/opt/neodolphin" \
  -DCMAKE_DISABLE_FIND_PACKAGE_KF6UserFeedback=ON \
  -DBUILD_TESTING=OFF
cmake --build build -j 6
```

Review DNF transactions; build dependencies may affect system packages. Do not run `sudo cmake --install` or `cmake --install`: upstream installation rules still contain Dolphin components. The preview installer registers the build-tree executable instead of installing a standalone package.

Close all NeoDolphin and older experimental windows before installing or migrating. Back up an existing profile first.

```bash
bash scripts/install.sh install "$PWD"
~/.local/bin/neodolphin
```

The launcher isolates XDG config/data/cache/state in `~/.local/share/neodolphin/profile`. The original experimental profile `~/.local/dolphin-custom-test` is copied only on first installation. The application shares the user D-Bus session under its own names. Isolation is not a security sandbox; it still accesses real files, and per-directory metadata may be shared with other applications.

## Default directory handler

```bash
bash scripts/install.sh status
bash scripts/install.sh default
xdg-mime query default inode/directory
xdg-open "$HOME"
```

Expected desktop ID: `local.neodolphin.dolphin.desktop`. Revert with `bash scripts/install.sh restore-default`. The standard `org.freedesktop.FileManager1` service is not claimed by NeoDolphin, so some applications may still open original Dolphin.

## Tests

```bash
cmake -S . -B build-tests -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_DISABLE_FIND_PACKAGE_KF6UserFeedback=ON \
  -DBUILD_TESTING=ON
cmake --build build-tests --target neoworkspacestatetest -j 6
QT_QPA_PLATFORM=offscreen ctest --test-dir build-tests \
  -R '^neoworkspacestatetest$' --output-on-failure
```

A successful CTest run must report one test executed and zero failures, not merely exit successfully with no matching tests. The module covers serialized workspace state; GUI and integration behavior require additional testing.

## Removal (preview)

Close NeoDolphin, run `bash scripts/install.sh restore-default`, and remove only the managed launcher and desktop entry after checking their contents. Keep the profile for recovery. The installer does not yet implement automatic uninstall. Never remove the system Dolphin package or its settings. Keep the source tree until the launcher is removed.
