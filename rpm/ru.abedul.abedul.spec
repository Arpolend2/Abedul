%define __provides_exclude_from ^(%{_datadir}/%{name}/lib/|%{_datadir}/%{name}/ru/auroraos/amberpdf/).*$
%define __requires_exclude ^lib(jpeg|turbojpeg|pdfium|amberpdf|amberpdfqmlplugin)\\.so.*$

Name:       ru.abedul.abedul
Summary:    Native Overleaf client for Aurora OS
Version:    2.1.2
Release:    10
Group:      Qt/Qt
License:    GPL-3.0-only and BSD-3-Clause and IJG and X11
URL:        https://github.com/Arpolend2/Abedul
Source0:    %{name}-%{version}.tar.bz2

Requires:       sailfishsilica-qt5 >= 0.10.9
Requires:       aurora-controls
Requires:       qt5-qtgraphicaleffects
Requires:       nemo-qml-plugin-notifications-qt5
BuildRequires:  pkgconfig(auroraapp)
BuildRequires:  pkgconfig(aurorawebview)
BuildRequires:  pkgconfig(runtime-manager-qt5)
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Gui)
BuildRequires:  pkgconfig(Qt5Network)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(zlib)
BuildRequires:  qt5-qttools-linguist

%description
An independently developed native Overleaf client for Aurora OS.

%prep
%autosetup

%build
%cmake -GNinja -DABEDUL_PACKAGE_RELEASE=%{release}
%ninja_build

%install
%ninja_install

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%defattr(644,root,root,-)
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
