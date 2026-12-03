QT += core gui qml quick quickcontrols2

CONFIG += c++17 release
VERSION = 0.5.0
DEFINES += APP_VERSION=\\\"$$VERSION\\\"
TARGET = riasdelta
TEMPLATE = app

HEADERS += \
    src/alerts.h \
    src/audio.h \
    src/battery.h \
    src/processing.h \
    src/run.h \
    src/session.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/alerts.cpp \
    src/audio.cpp \
    src/battery.cpp \
    src/processing.cpp \
    src/session.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
