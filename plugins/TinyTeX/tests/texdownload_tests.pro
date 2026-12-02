TEMPLATE = app
CONFIG += console testcase c++11
CONFIG -= app_bundle
QT = core network testlib
TARGET = texdownload_tests
INCLUDEPATH += ../src
SOURCES += texdownload_tests.cpp ../src/texdownload.cpp
HEADERS += ../src/texdownload.h
