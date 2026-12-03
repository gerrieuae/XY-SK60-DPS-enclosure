QT       += core gui widgets websockets

TARGET    = xysk60-qt-control
TEMPLATE  = app
CONFIG   += c++17

SOURCES += \
    src/main.cpp \
    src/mainWindow.cpp

HEADERS += \
    src/mainWindow.h

RESOURCES += \
    resources/icons.qrc
