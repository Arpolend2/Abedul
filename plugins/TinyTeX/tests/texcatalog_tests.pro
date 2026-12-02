TEMPLATE = app
CONFIG += console testcase c++11
CONFIG -= app_bundle
QT = core testlib
TARGET = texcatalog_tests
INCLUDEPATH += ../src
SOURCES += texcatalog_tests.cpp ../src/texcatalog.cpp
HEADERS += ../src/texcatalog.h
