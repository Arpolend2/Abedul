Name:       ru.abedul.tinytex
Summary:    Offline TeX service for Abedul
Version:    2.1.3
Release:    17
Group:      Qt/Qt
License:    GPL-3.0-only AND GPL-3.0-or-later AND LicenseRef-TeXLive AND LicenseRef-CMSuper
Source0:    %{name}-%{version}.tar.bz2

# The bundled TeX tree includes unused tools; only pdfTeX is supported.
%global __requires_exclude_from ^%{_datadir}/%{name}/tinytex/
%global __provides_exclude_from ^%{_datadir}/%{name}/tinytex/

%global __brp_strip_binaries /bin/sh %{_sourcedir}/tinytex-rpm-strip binaries %{_libexecdir} %{__strip}
%global __brp_strip_shared /bin/sh %{_sourcedir}/tinytex-rpm-strip shared %{_libexecdir} %{__strip}
%global __brp_strip_static %{nil}
%global __brp_strip_comment_note /bin/sh %{_sourcedir}/tinytex-rpm-strip comment-note %{_libexecdir} %{__strip} %{__objdump}

BuildRequires:  pkgconfig(auroraapp)
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5Gui)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  pkgconfig(Qt5Network)
BuildRequires:  pkgconfig(liblzma)
BuildRequires:  pkgconfig(zlib)
BuildRequires:  cmake
BuildRequires:  ninja
BuildRequires:  make

%ifarch aarch64
Requires: libc.so.6(GLIBC_2.29)(64bit)
Requires: libm.so.6(GLIBC_2.29)(64bit)
Requires: libz.so.1()(64bit)
Requires: libbz2.so.1()(64bit)
%else
Requires: libc.so.6(GLIBC_2.29)
Requires: libm.so.6(GLIBC_2.29)
Requires: libz.so.1
Requires: libbz2.so.1
%endif

%description
Offline compilation service for Abedul, including an ARM64 or armv7hl TeX runtime.

%prep
%autosetup

%build
%cmake -GNinja -DABEDUL_PACKAGE_VERSION=%{version}-%{release}
%ninja_build

%install
%ninja_install

%files
%{_bindir}/%{name}
%{_libexecdir}/%{name}
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
%{_datadir}/common/ru.abedul/tinytex
