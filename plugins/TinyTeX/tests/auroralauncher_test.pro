TEMPLATE = app
CONFIG += console c++11
CONFIG -= app_bundle qt
QT -= core gui
TARGET = auroralauncher_test
DEFINES += ABEDUL_AURORA_OUTER_SANDBOX
SOURCES += ../src/sandboxlauncher.cpp
