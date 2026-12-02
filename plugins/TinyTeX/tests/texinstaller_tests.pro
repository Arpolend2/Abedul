TEMPLATE = app
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
QT = core network testlib
PKGCONFIG += liblzma
TARGET = texinstaller_tests
INCLUDEPATH += ../src
SOURCES += texinstaller_tests.cpp ../src/texinstaller.cpp ../src/texcatalog.cpp \
           ../src/texverification.cpp ../src/texarchive.cpp ../src/texdownload.cpp ../src/texstore.cpp
HEADERS += ../src/texinstaller.h ../src/texcatalog.h ../src/texverification.h \
           ../src/texarchive.h ../src/texdownload.h ../src/texstore.h
