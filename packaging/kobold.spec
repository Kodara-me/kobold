# Builds Kobold for Fedora from the last commit of this checkout (SPEC-INSTALL.md §6). scripts/install.sh
# makes the source archive and gives the snapshot; a build without a snapshot is a release.

# No changelog: the release notes are in docs/release-notes/.
%global source_date_epoch_from_changelog 0

Name:           kobold
Version:        0.3.0
Release:        %{?snapshot:0.%{snapshot}}%{!?snapshot:1}%{?dist}
Summary:        Synchronize Komga books with a Kobo e-reader

License:        MIT
URL:            https://github.com/Kodara-me/kobold
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  appstream
BuildRequires:  boost-devel
BuildRequires:  cmake
BuildRequires:  desktop-file-utils
BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  gettext
BuildRequires:  glib2-devel
BuildRequires:  json-devel
BuildRequires:  libadwaita-devel
BuildRequires:  libarchive-devel
BuildRequires:  libcurl-devel
BuildRequires:  libjpeg-turbo-devel
BuildRequires:  libpng-devel
BuildRequires:  libsecret-devel
BuildRequires:  libwebp-devel
BuildRequires:  libxml2-devel
BuildRequires:  ninja-build
BuildRequires:  poppler-cpp-devel
BuildRequires:  sqlite-devel
# The tests open the window on a virtual display, and use a fake Komga server and a fake keyring.
BuildRequires:  dbus-daemon
BuildRequires:  python3-dbus
BuildRequires:  python3-gobject
BuildRequires:  sqlite
BuildRequires:  xorg-x11-server-Xvfb

Requires:       hicolor-icon-theme
Requires:       udisks2
# The tools that convert books, kepubify and Kindle Comic Converter, are not in Fedora: `kobold doctor`
# tells where to find them. 7-Zip opens comics for the second one.
Recommends:     7zip

%description
Kobold copies books from a Komga server, and from folders of your own, to Kobo
e-readers connected over USB, and sends the reading progress back to Komga. It
has an application for GNOME (kobold-gui) and a command line (kobold).

%prep
%autosetup

%build
%cmake -G Ninja -DBUILD_TESTING=ON
%cmake_build

%install
%cmake_install
%find_lang %{name}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/me.kodara.kobold.desktop
appstreamcli validate --no-net %{buildroot}%{_datadir}/metainfo/me.kodara.kobold.metainfo.xml
%ctest

%files -f %{name}.lang
%license LICENSE
%doc README.md
%{_bindir}/kobold
%{_bindir}/kobold-gui
%{_datadir}/applications/me.kodara.kobold.desktop
%{_datadir}/icons/hicolor/*/places/folder-kobold.svg
%{_datadir}/icons/hicolor/scalable/apps/me.kodara.kobold.svg
%{_datadir}/kobold/
%{_datadir}/metainfo/me.kodara.kobold.metainfo.xml
