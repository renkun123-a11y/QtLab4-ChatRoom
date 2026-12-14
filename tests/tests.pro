QT += core network testlib

TEMPLATE = app
TARGET = tst_chat

CONFIG += c++17 console testcase

win32-g++ {
    QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
}
win32-msvc* {
    QMAKE_CXXFLAGS += /utf-8
}

INCLUDEPATH += \
    ../common \
    ../server

SOURCES += \
    tst_chat.cpp \
    ../common/protocol.cpp \
    ../server/chatserver.cpp \
    ../server/logwriter.cpp

HEADERS += \
    ../common/protocol.h \
    ../server/chatserver.h \
    ../server/logwriter.h
