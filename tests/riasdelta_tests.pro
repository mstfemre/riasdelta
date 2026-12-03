QT += core gui quick quickcontrols2 testlib
CONFIG += c++17 testcase
TARGET = riasdelta_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/session.h ../src/alerts.h ../src/audio.h ../src/battery.h ../src/processing.h ../src/theme.h ../src/translator.h
SOURCES += riasdelta_tests.cpp ../src/session.cpp ../src/alerts.cpp ../src/audio.cpp ../src/battery.cpp ../src/processing.cpp ../src/theme.cpp ../src/translator.cpp
DEFINES += SRCDIR=\\\"$$PWD\\\"
