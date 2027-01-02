# The microphone's session logic (9.5.0) against a scripted StreamTweak. README.md
QT = core network
TEMPLATE = app
TARGET = tst_micshare
CONFIG += console c++17
CONFIG -= app_bundle

ROOT = $$PWD/../..
INCLUDEPATH += $$ROOT/app $$ROOT/libs/windows/include/x64 $$ROOT/libs/windows/include/x64/SDL2
LIBS += -L$$ROOT/libs/windows/lib/x64 -llibcrypto -lSDL2 -lws2_32 -lavrt -lole32
DEFINES += SDL_MAIN_HANDLED

SOURCES += \
    $$PWD/tst_micshare.cpp \
    $$ROOT/app/HostMetricsPoller.cpp \
    $$ROOT/app/streaming/clipboardcrypto.cpp \
    $$ROOT/app/streaming/micpacket.cpp \
    $$ROOT/app/streaming/micrecorder.cpp \
    $$ROOT/app/streaming/micsender.cpp \
    $$ROOT/app/streaming/micshare.cpp
HEADERS += \
    $$ROOT/app/HostMetricsPoller.h \
    $$ROOT/app/StreamTweakBridge.h \
    $$ROOT/app/streaming/micshare.h
