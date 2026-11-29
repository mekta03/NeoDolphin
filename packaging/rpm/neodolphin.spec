# SPDX-License-Identifier: GPL-2.0-or-later
Name:           neodolphin
Version:        1.0.0
Release:        0.1.rc1%{?dist}
Summary:        Workspace-oriented KDE Dolphin fork (release candidate)
# Preliminary source license inventory; review before public distribution.
License:        GPL-2.0-or-later AND GPL-2.0-only AND GPL-3.0-only AND LGPL-2.0-or-later AND LGPL-2.0-only AND LGPL-2.1-only AND LGPL-3.0-only AND MIT AND BSD-2-Clause AND BSD-3-Clause AND CC0-1.0
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  extra-cmake-modules >= 6.23
BuildRequires:  desktop-file-utils
BuildRequires:  binutils
Requires:       bash
# Local RC: install the matching Fedora Dolphin build dependencies via dnf builddep dolphin.
# The complete explicit BuildRequires inventory is a public-release prerequisite.

%description
Independent file manager based on KDE Dolphin 26.08.3 with vertical tabs,
workspaces and tab groups. Uses a separate user profile and private libraries.
Does not register the upstream Dolphin D-Bus service or change MIME defaults.

%prep
%autosetup

%build
cmake -S . -B build-rpm -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_CXX_FLAGS="%{optflags}" \
    -DCMAKE_DISABLE_FIND_PACKAGE_KF6UserFeedback=ON \
    -DNEODOLPHIN_STANDALONE=ON -DBUILD_TESTING=OFF
cmake --build build-rpm --target dolphin --parallel %{_smp_build_ncpus}

%install
DESTDIR="%{buildroot}" cmake --install build-rpm --component NeoDolphinStandalone
install -Dpm 0755 packaging/rpm/neodolphin %{buildroot}%{_bindir}/neodolphin
install -Dpm 0644 packaging/rpm/local.neodolphin.dolphin.desktop %{buildroot}%{_datadir}/applications/local.neodolphin.dolphin.desktop
install -Dpm 0644 src/icons/local.neodolphin.dolphin.svg %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/local.neodolphin.dolphin.svg

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/local.neodolphin.dolphin.desktop
bash -n %{buildroot}%{_bindir}/neodolphin
private=%{buildroot}%{_libexecdir}/neodolphin
for elf in "$private/neodolphin-bin" "$private"/libneodolphin*.so.6; do
    test -f "$elf"
    readelf -d "$elf" | grep -F '$ORIGIN'
    if readelf -d "$elf" | grep -E 'NEEDED.*libdolphin(private|vcs)'; then exit 1; fi
    if ldd "$elf" | grep -F 'not found'; then exit 1; fi
done

%files
%license COPYING COPYING.DOC LICENSES/
%doc README.md README.ru.md CHANGELOG.md BUILD.md packaging/rpm/README.md
%{_bindir}/neodolphin
%dir %{_libexecdir}/neodolphin
%{_libexecdir}/neodolphin/neodolphin-bin
%{_libexecdir}/neodolphin/libneodolphinprivate.so.*
%{_libexecdir}/neodolphin/libneodolphinvcs.so.*
%{_datadir}/applications/local.neodolphin.dolphin.desktop
%{_datadir}/icons/hicolor/scalable/apps/local.neodolphin.dolphin.svg
