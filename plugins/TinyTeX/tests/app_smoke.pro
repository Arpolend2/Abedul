TEMPLATE = app
CONFIG += console c++11 link_pkgconfig
CONFIG -= app_bundle
QT = core gui quick dbus network
PKGCONFIG += auroraapp runtime-manager-qt5 liblzma
TARGET = tinytex_app_smoke
LIBS += -lz
INCLUDEPATH += ../src
SOURCES += ../src/main.cpp ../src/service.cpp ../src/projectsnapshot.cpp ../src/compilejob.cpp \
           ../src/cachecontroller.cpp \
           ../src/texinstaller.cpp ../src/texcatalog.cpp ../src/texverification.cpp \
           ../src/texarchive.cpp ../src/texdownload.cpp ../src/texstore.cpp
HEADERS += ../src/service.h ../src/projectsnapshot.h ../src/compilejob.h ../src/texinstaller.h \
           ../src/cachecontroller.h \
           ../src/texcatalog.h ../src/texverification.h ../src/texarchive.h ../src/texdownload.h ../src/texstore.h
