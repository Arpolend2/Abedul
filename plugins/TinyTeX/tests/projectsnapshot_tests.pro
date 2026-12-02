TEMPLATE = app
CONFIG += console testcase c++11
CONFIG -= app_bundle
QT = core testlib
TARGET = projectsnapshot_tests
INCLUDEPATH += ../src
SOURCES += projectsnapshot_tests.cpp ../src/projectsnapshot.cpp
HEADERS += ../src/projectsnapshot.h
