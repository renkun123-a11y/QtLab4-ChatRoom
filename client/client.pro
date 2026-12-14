QT += core gui widgets network

TEMPLATE = app
TARGET = ChatClient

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
    clientwindow.cpp \
    chatview.cpp \
    ../common/protocol.cpp \
    ../common/appinfo.cpp \
    ../common/userlistwidget.cpp

HEADERS += \
    clientwindow.h \
    chatview.h \
    ../common/protocol.h \
    ../common/appinfo.h \
    ../common/userlistwidget.h

RESOURCES += ../common/resources.qrc
