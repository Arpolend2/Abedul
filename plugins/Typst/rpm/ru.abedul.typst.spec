Name:       ru.abedul.typst
Summary:    Offline Typst service for Abedul
Version:    2.1.3
Release:    10
Group:      Qt/Qt
License:    GPL-3.0-only AND Apache-2.0 AND LicenseRef-Typst-ThirdParty
Source0:    %{name}-%{version}.tar.bz2

# Keep the pinned upstream executable byte-for-byte intact.
%global __brp_strip_comment_note %{nil}

BuildRequires: pkgconfig(auroraapp)
BuildRequires: pkgconfig(Qt5Core)
BuildRequires: pkgconfig(Qt5DBus)
BuildRequires: pkgconfig(Qt5Network)
BuildRequires: pkgconfig(Qt5Gui)
BuildRequires: pkgconfig(Qt5Quick)
BuildRequires: cmake
BuildRequires: ninja
BuildRequires: zlib-devel

%description
Offline PDF compilation for Abedul using the official ARMv7 or ARM64 musl Typst runtime.
The bundled runtime's third-party licenses are included in runtime/NOTICE.

%prep
%autosetup

%build
%cmake -GNinja -DABEDUL_PACKAGE_VERSION=%{version}-%{release}
%ninja_build -j2

%install
%ninja_install

%files
%{_bindir}/%{name}
%{_libexecdir}/%{name}
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
%{_datadir}/common/ru.abedul/typst
