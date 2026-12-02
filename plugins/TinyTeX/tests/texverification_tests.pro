TEMPLATE = app
CONFIG += console testcase c++11
CONFIG -= app_bundle
QT = core testlib
TARGET = texverification_tests
INCLUDEPATH += ../src
SOURCES += texverification_tests.cpp ../src/texverification.cpp
HEADERS += ../src/texverification.h
