QT += core gui qml quick quickcontrols2

CONFIG += c++17 release
TARGET = riasdelta
TEMPLATE = app

HEADERS += \
    src/audio.h \
    src/battery.h \
    src/processing.h \
    src/run.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/audio.cpp \
    src/battery.cpp \
    src/processing.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
