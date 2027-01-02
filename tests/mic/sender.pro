# The sender alone (9.5.0) on a microphone made up by the test: mute, stop and what was recorded
# across them. No real microphone is ever opened: micrecorder.cpp is not even built in. README.md
TEMPLATE = app
TARGET = tst_micsender
CONFIG += console c++17
CONFIG -= qt app_bundle

ROOT = $$PWD/../..
INCLUDEPATH += $$ROOT/app $$ROOT/libs/windows/include/x64 $$ROOT/libs/windows/include/x64/SDL2
LIBS += -L$$ROOT/libs/windows/lib/x64 -llibcrypto -lSDL2 -lws2_32 -lavrt
DEFINES += SDL_MAIN_HANDLED

SOURCES += \
    $$PWD/tst_micsender.cpp \
    $$ROOT/app/streaming/micpacket.cpp \
    $$ROOT/app/streaming/micsender.cpp
HEADERS += \
    $$ROOT/app/streaming/input/padcombo.h \
    $$ROOT/app/streaming/micpacket.h \
    $$ROOT/app/streaming/micrecorder.h \
    $$ROOT/app/streaming/micsender.h
