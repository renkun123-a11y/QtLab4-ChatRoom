QT += core gui widgets network

TEMPLATE = app
TARGET = ChatServer

CONFIG += c++17

win32-g++ {
    QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
}
win32-msvc* {
    QMAKE_CXXFLAGS += /utf-8
}

INCLUDEPATH += \
    . \
    ../common

SOURCES += \
    main.cpp \
    serverwindow.cpp \
    chatserver.cpp \
    logwriter.cpp \
    ../common/protocol.cpp \
    ../common/appinfo.cpp \
    ../common/userlistwidget.cpp

HEADERS += \
    serverwindow.h \
    chatserver.h \
    logwriter.h \
    ../common/protocol.h \
    ../common/appinfo.h \
    ../common/userlistwidget.h

RESOURCES += ../common/resources.qrc
