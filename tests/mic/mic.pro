# The shared microphone's packet and sender (9.5.0), without Qt or the app. Build and run: README.md
TEMPLATE = app
TARGET = tst_mic
CONFIG += console c++17
CONFIG -= qt app_bundle

ROOT = $$PWD/../..
INCLUDEPATH += $$ROOT/app $$ROOT/libs/windows/include/x64 $$ROOT/libs/windows/include/x64/SDL2
LIBS += -L$$ROOT/libs/windows/lib/x64 -llibcrypto -lSDL2 -lws2_32 -lavrt -lole32
DEFINES += SDL_MAIN_HANDLED

SOURCES += \
    $$PWD/tst_mic.cpp \
    $$ROOT/app/streaming/micpacket.cpp \
    $$ROOT/app/streaming/micrecorder.cpp \
    $$ROOT/app/streaming/micsender.cpp
HEADERS += \
    $$ROOT/app/streaming/micpacket.h \
    $$ROOT/app/streaming/micrecorder.h \
    $$ROOT/app/streaming/micsender.h
