QT       += core gui widgets serialport

TARGET    = DPS_UART
TEMPLATE  = app
CONFIG   += c++17

SOURCES += \
    src/main.cpp \
    src/mainWindow.cpp \
    src/modbusMaster.cpp

HEADERS += \
    src/mainWindow.h \
    src/modbusMaster.h

RESOURCES += \
    resources/icons.qrc
