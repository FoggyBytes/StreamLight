# quickdialogs2 is here for one thing: the native file picker used to choose a per-host
# stage background. It is part of the base MSVC kit, so it costs nothing to have available,
# but note that it adds QtQuick/Dialogs to the deployed QML module set — a build that skips
# windeployqt will start and then fail to load the Home screen.
QT += core quick network quickcontrols2 svg quickdialogs2
CONFIG += c++17

unix:!macx {
    TARGET = moonlight
} else {
    # On macOS, this is the name displayed in the global menu bar
    TARGET = StreamLight
}

include(../globaldefs.pri)

# Precompile QML files to avoid writing qmlcache on portable versions.
# Since this binds the app against the Qt runtime version, we will only
# do this for Windows and Mac (when disable-prebuilts is not defined),
# since they always ship with the matching build of the Qt runtime.
!disable-prebuilts {
    win32|macx {
        CONFIG(release, debug|release) {
            CONFIG += qtquickcompiler
        }
    }
}

TEMPLATE = app

# The following define makes your compiler emit warnings if you use
# any feature of Qt which has been marked as deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if you use deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

win32 {
    contains(QT_ARCH, x86_64) {
        LIBS += -L$$PWD/../libs/windows/lib/x64
        INCLUDEPATH += $$PWD/../libs/windows/include/x64 $$PWD/../libs/windows/include/x64/SDL2
    }
    contains(QT_ARCH, arm64) {
        LIBS += -L$$PWD/../libs/windows/lib/arm64
        INCLUDEPATH += $$PWD/../libs/windows/include/arm64 $$PWD/../libs/windows/include/arm64/SDL2
    }

    INCLUDEPATH += $$PWD/../libs/windows/include
    # hid.lib and cfgmgr32.lib: DualSense waveform haptics (7.0.0, dualsensehid.cpp, dualsensehaptics.cpp)
    LIBS += dcomp.lib advapi32.lib avrt.lib ws2_32.lib winmm.lib dxva2.lib ole32.lib gdi32.lib user32.lib d3d9.lib dwmapi.lib dbghelp.lib iphlpapi.lib shell32.lib hid.lib cfgmgr32.lib
    # taskschd, oleaut32 and secur32: the sign-in task; wtsapi32: is the session locked (8.2.0, backend/signinlaunch.cpp)
    LIBS += taskschd.lib oleaut32.lib secur32.lib wtsapi32.lib
}
# 8.4.0: SettingsScreen.qml, compiled to C++ by qmlcachegen, passed the 65,279 sections a plain
# COFF object can hold when the TV tab went in (C1128). /bigobj lifts the limit; it changes the
# object format only, not the code.
win32-msvc: QMAKE_CXXFLAGS += /bigobj
macx:!disable-prebuilts {
    INCLUDEPATH += $$PWD/../libs/mac/include $$PWD/../libs/mac/include/SDL2
    LIBS += -L$$PWD/../libs/mac/lib
}

unix:if(!macx|disable-prebuilts) {
    CONFIG += link_pkgconfig
    # No SDL2_ttf since 8.3.0, here as on Windows: the overlays are painted with QPainter.
    PKGCONFIG += openssl sdl2

    # We have our own optimized libopus.a for Steam Link
    if(!config_SL|disable-prebuilts) {
        PKGCONFIG += opus
    }

    !disable-ffmpeg {
        packagesExist(libavcodec) {
            PKGCONFIG += libavcodec libavutil libswscale
            CONFIG += ffmpeg

            !disable-libva {
                packagesExist(libva) {
                    !disable-x11 {
                        packagesExist(libva-x11) {
                            CONFIG += libva-x11
                        }
                    }
                    !disable-wayland {
                        packagesExist(libva-wayland) {
                            CONFIG += libva-wayland
                        }
                    }
                    !disable-libdrm {
                        packagesExist(libva-drm) {
                            CONFIG += libva-drm
                        }
                    }
                    CONFIG += libva
                }
            }

            !disable-libvdpau {
                packagesExist(vdpau) {
                    CONFIG += libvdpau
                }
            }

            !disable-mmal {
                packagesExist(mmal) {
                    PKGCONFIG += mmal
                    CONFIG += mmal
                }
            }

            !disable-libdrm {
                packagesExist(libdrm) {
                    PKGCONFIG += libdrm
                    CONFIG += libdrm
                }
            }

            # Disabled by default due to reliability issues. See #1314.
            # CUDA interop is superseded by VDPAU and Vulkan Video.
            enable-cuda {
                packagesExist(ffnvcodec) {
                    PKGCONFIG += ffnvcodec
                    CONFIG += cuda
                }
            }

            !disable-libplacebo {
                packagesExist(libplacebo) {
                    PKGCONFIG += libplacebo
                    CONFIG += libplacebo
                }
            }
        }

        !disable-wayland {
            packagesExist(wayland-client) {
                CONFIG += wayland
                PKGCONFIG += wayland-client
            }
        }

        !disable-x11 {
            packagesExist(x11) {
                DEFINES += HAS_X11
                PKGCONFIG += x11
            }
        }
    }
}
win32 {
    # No SDL2_ttf since 8.3.0: the overlays are painted with QPainter (overlaymanager.cpp), and its
    # DLL is no longer in libs/ (libs/README.md).
    LIBS += -llibssl -llibcrypto -lSDL2 -lavcodec -lavutil -lswscale -lopus -ldxgi -ld3d11 -llibplacebo
    CONFIG += ffmpeg libplacebo
}
win32:!winrt {
    CONFIG += discord-rpc
}
macx {
    !disable-prebuilts {
        LIBS += -lssl.3 -lcrypto.3 -lavcodec.62 -lavutil.60 -lswscale.9 -lopus -lSDL2
        CONFIG += discord-rpc
    }

    LIBS += -lobjc -framework VideoToolbox -framework AVFoundation -framework CoreVideo -framework CoreGraphics -framework CoreMedia -framework AppKit -framework Metal -framework QuartzCore
    CONFIG += ffmpeg
}

SOURCES += \
    backend/nvaddress.cpp \
    backend/linkspeed.cpp \
    backend/linkmatcher.cpp \
    backend/powerstatus.cpp \
    backend/windowmove.cpp \
    backend/devgrab.cpp \
    backend/windowchrome.cpp \
    backend/uisound.cpp \
    backend/uianimationdriver.cpp \
    backend/logsandcache.cpp \
    backend/gameart.cpp \
    backend/windowslocation.cpp \
    backend/xboxpadpower.cpp \
    backend/steamartwork.cpp \
    backend/signinlaunch.cpp \
    backend/tvlink.cpp \
    backend/huesyncclient.cpp \
    backend/pyrowavetest.cpp \
    backend/pyrowaveudpprobe.cpp \
    backend/gradientimage.cpp \
    backend/launchgate.cpp \
    streaming/launchcurtain.cpp \
    backend/nvapp.cpp \
    cli/pair.cpp \
    main.cpp \
    backend/computerseeker.cpp \
    backend/identitymanager.cpp \
    backend/nvcomputer.cpp \
    backend/nvhttp.cpp \
    backend/nvpairingmanager.cpp \
    backend/computermanager.cpp \
    backend/boxartmanager.cpp \
    backend/richpresencemanager.cpp \
    cli/commandlineparser.cpp \
    cli/listapps.cpp \
    cli/quitstream.cpp \
    cli/startstream.cpp \
    settings/mappingfetcher.cpp \
    settings/theme.cpp \
    settings/inputhints.cpp \
    settings/streamingpreferences.cpp \
    settings/appsettings.cpp \
    settings/playtime.cpp \
    settings/videooptions.cpp \
    settings/shortcutmanager.cpp \
    streaming/input/abstouch.cpp \
    streaming/input/dualsensehaptics.cpp \
    streaming/input/dualsensehid.cpp \
    streaming/input/gamepad.cpp \
    streaming/input/input.cpp \
    streaming/input/keyboard.cpp \
    streaming/input/mouse.cpp \
    streaming/input/reltouch.cpp \
    streaming/session.cpp \
    streaming/clipboardsync.cpp \
    streaming/clipboardcrypto.cpp \
    streaming/micpacket.cpp \
    streaming/micrecorder.cpp \
    streaming/micsender.cpp \
    streaming/micshare.cpp \
    streaming/audio/audio.cpp \
    streaming/audio/renderers/sdlaud.cpp \
    gui/computermodel.cpp \
    gui/appmodel.cpp \
    StreamTweakBridge.cpp \
    HostMetricsPoller.cpp \
    singleinstance.cpp \
    XboxTileArtwork.cpp \
    SessionTelemetrySampler.cpp \
    TailscaleManager.cpp \
    streaming/bandwidth.cpp \
    streaming/streamutils.cpp \
    path.cpp \
    storereset.cpp \
    settings/mappingmanager.cpp \
    gui/sdlgamepadkeynavigation.cpp \
    streaming/video/overlaymanager.cpp \
    streaming/video/streamsettingsoverlay.cpp \
    streaming/video/quickmenuoverlay.cpp \
    streaming/vrrratepolicy.cpp \
    backend/systemproperties.cpp \
    backend/appupdate.cpp \
    backend/networkbuffers.cpp \
    diagnostics/gputrace.cpp \
    wm.cpp

HEADERS += \
    SDL_compat.h \
    backend/nvaddress.h \
    backend/linkspeed.h \
    backend/linkmatcher.h \
    backend/powerstatus.h \
    backend/windowmove.h \
    backend/devgrab.h \
    backend/windowchrome.h \
    backend/uisound.h \
    backend/uianimationdriver.h \
    backend/logsandcache.h \
    backend/gameart.h \
    backend/windowslocation.h \
    backend/xboxpadpower.h \
    backend/steamartwork.h \
    backend/signinlaunch.h \
    backend/tvlink.h \
    backend/huesyncclient.h \
    backend/pyrowavetest.h \
    backend/pyrowaveudpprobe.h \
    logfile.h \
    backend/gradientimage.h \
    backend/launchgate.h \
    streaming/launchcurtain.h \
    backend/nvapp.h \
    backend/librarysearch.h \
    cli/pair.h \
    settings/mappingfetcher.h \
    utils.h \
    backend/computerseeker.h \
    backend/identitymanager.h \
    backend/nvcomputer.h \
    backend/nvhttp.h \
    backend/nvpairingmanager.h \
    backend/computermanager.h \
    backend/boxartmanager.h \
    backend/richpresencemanager.h \
    cli/commandlineparser.h \
    cli/listapps.h \
    cli/quitstream.h \
    cli/startstream.h \
    settings/theme.h \
    settings/inputhints.h \
    settings/streamingpreferences.h \
    settings/appsettings.h \
    settings/playtime.h \
    settings/videooptions.h \
    settings/shortcutmanager.h \
    streaming/input/input.h \
    streaming/input/padcombo.h \
    streaming/input/padmouse.h \
    streaming/input/dualsensehaptics.h \
    streaming/input/dualsensehid.h \
    streaming/input/dualsensetriggers.h \
    ../third-party/saxense/packet.h \
    streaming/session.h \
    streaming/clipboardsync.h \
    streaming/clipboardcrypto.h \
    streaming/micpacket.h \
    streaming/micrecorder.h \
    streaming/micsender.h \
    streaming/micshare.h \
    streaming/audio/renderers/renderer.h \
    streaming/audio/renderers/sdl.h \
    gui/computermodel.h \
    gui/appmodel.h \
    StreamTweakBridge.h \
    HostMetricsPoller.h \
    singleinstance.h \
    XboxTileArtwork.h \
    SessionTelemetrySampler.h \
    TailscaleManager.h \
    streaming/video/decoder.h \
    streaming/vrrratepolicy.h \
    streaming/bandwidth.h \
    streaming/streamutils.h \
    path.h \
    storereset.h \
    settings/mappingmanager.h \
    gui/sdlgamepadkeynavigation.h \
    streaming/video/overlaymanager.h \
    streaming/video/streamsettingsoverlay.h \
    streaming/video/quickmenuoverlay.h \
    backend/systemproperties.h \
    windowsvblankvirtualization.h \
    backend/networkbuffers.h \
    diagnostics/gputrace.h \
    streaming/video/pyrowave/pyrowavebitrate.h \
    streaming/video/pyrowave/pyrowavebandwidth.h \
    streaming/video/pyrowave/pyrowavecalibrationpolicy.h \
    streaming/video/pyrowave/pyrowavelinkpolicy.h \
    streaming/video/pyrowave/pyrowaveprotocol.h \
    backend/appupdate.h

# Platform-specific renderers and decoders
ffmpeg {
    message(FFmpeg decoder selected)

    DEFINES += HAVE_FFMPEG
    SOURCES += \
        streaming/video/ffmpeg.cpp \
        streaming/video/ffmpeg-renderers/genhwaccel.cpp \
        streaming/video/ffmpeg-renderers/sdlvid.cpp \
        streaming/video/ffmpeg-renderers/swframemapper.cpp \
        streaming/video/ffmpeg-renderers/pacer/pacer.cpp \
        streaming/video/ffmpeg-renderers/pacer/vrrpacingworker.cpp \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrtimingcontroller.cpp \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrtargetwaiter.cpp \
        streaming/video/ffmpeg-renderers/pacer/vrr/profile.cpp

    HEADERS += \
        streaming/video/ffmpeg.h \
        streaming/video/incomingframetiming.h \
        streaming/video/ffmpeg-renderers/renderer.h \
        streaming/video/ffmpeg-renderers/genhwaccel.h \
        streaming/video/ffmpeg-renderers/sdlvid.h \
        streaming/video/ffmpeg-renderers/swframemapper.h \
        streaming/video/ffmpeg-renderers/pacer/pacer.h \
        streaming/video/ffmpeg-renderers/pacer/pacertelemetry.h \
        streaming/video/ffmpeg-renderers/pacer/vrrpacingworker.h \
        streaming/video/ffmpeg-renderers/ivrrframepresenter.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrtypes.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/presentationtiming.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/prediction.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/recentreadiness.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/readinesswindow.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/readinessfeedback.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/smoothnessfeedback.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrtimingcontroller.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrframedroppolicy.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrtargetwaiter.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/vrrcatchup.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/receivedeadline.h \
        streaming/video/ffmpeg-renderers/vrrpreparedframe.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/profile.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/profilecodec.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/intervalbuffer.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/meanmissbuffer.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/reserve.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/tracequeue.h \
        streaming/video/ffmpeg-renderers/pacer/vrr/workload.h
}
libva {
    message(VAAPI renderer selected)

    PKGCONFIG += libva
    DEFINES += HAVE_LIBVA
    SOURCES += streaming/video/ffmpeg-renderers/vaapi.cpp
    HEADERS += streaming/video/ffmpeg-renderers/vaapi.h
}
libva-x11 {
    message(VAAPI X11 support enabled)

    PKGCONFIG += libva-x11
    DEFINES += HAVE_LIBVA_X11
}
libva-wayland {
    message(VAAPI Wayland support enabled)

    PKGCONFIG += libva-wayland
    DEFINES += HAVE_LIBVA_WAYLAND
}
libva-drm {
    message(VAAPI DRM support enabled)

    PKGCONFIG += libva-drm
    DEFINES += HAVE_LIBVA_DRM
}
libvdpau {
    message(VDPAU renderer selected)

    DEFINES += HAVE_LIBVDPAU
    SOURCES += streaming/video/ffmpeg-renderers/vdpau.cpp
    HEADERS += streaming/video/ffmpeg-renderers/vdpau.h
}
mmal {
    message(MMAL renderer selected)

    DEFINES += HAVE_MMAL
    SOURCES += streaming/video/ffmpeg-renderers/mmal.cpp
    HEADERS += streaming/video/ffmpeg-renderers/mmal.h

    # We suppress EGL usage when MMAL is available because MMAL has
    # significantly better performance than EGL on the Pi. Setting
    # this option allows EGL usage even if built with MMAL support.
    #
    # It is highly recommended to also build with 'gpuslow' to avoid
    # EGL being preferred if direct DRM rendering is available.
    allow-egl-with-mmal {
        message(Allowing EGL usage with MMAL enabled)

        DEFINES += ALLOW_EGL_WITH_MMAL
    }
}
libdrm {
    message(DRM renderer selected)

    DEFINES += HAVE_DRM
    SOURCES += streaming/video/ffmpeg-renderers/drm.cpp
    HEADERS += streaming/video/ffmpeg-renderers/drm.h

    linux {
        !disable-masterhooks {
            message(Master hooks enabled)
            DEFINES += HAVE_DRM_MASTER_HOOKS
            SOURCES += masterhook.c masterhook_internal.c
            LIBS += -ldl -pthread
        }
    }
}
cuda {
    message(CUDA support enabled)

    DEFINES += HAVE_CUDA
    SOURCES += streaming/video/ffmpeg-renderers/cuda.cpp
    HEADERS += streaming/video/ffmpeg-renderers/cuda.h

    # ffnvcodec uses libdl in cuda_load_functions()/cuda_free_functions()
    LIBS += -ldl
}
libplacebo {
    message(Vulkan support enabled via libplacebo)

    DEFINES += HAVE_LIBPLACEBO_VULKAN
    SOURCES += \
        streaming/video/ffmpeg-renderers/plvk.cpp \
        streaming/video/ffmpeg-renderers/plvk_c.c
    HEADERS += \
        streaming/video/ffmpeg-renderers/plvk.h
}
config_EGL {
    message(EGL renderer selected)

    CONFIG += egl
    DEFINES += HAVE_EGL
    SOURCES += \
        streaming/video/ffmpeg-renderers/eglvid.cpp \
        streaming/video/ffmpeg-renderers/egl_extensions.cpp \
        streaming/video/ffmpeg-renderers/eglimagefactory.cpp
    HEADERS += \
        streaming/video/ffmpeg-renderers/eglvid.h \
        streaming/video/ffmpeg-renderers/eglimagefactory.h
}
config_SL {
    message(Steam Link build configuration selected)

    !disable-prebuilts {
        # Link against our NEON-optimized libopus build
        LIBS += -L$$PWD/../libs/steamlink/lib
        INCLUDEPATH += $$PWD/../libs/steamlink/include
        LIBS += -lopus -larmasm -lNE10
    }

    DEFINES += EMBEDDED_BUILD STEAM_LINK HAVE_SLVIDEO HAVE_SLAUDIO
    LIBS += -lSLVideo -lSLAudio

    SOURCES += \
        streaming/video/slvid.cpp \
        streaming/audio/renderers/slaud.cpp
    HEADERS += \
        streaming/video/slvid.h \
        streaming/audio/renderers/slaud.h
}
win32 {
    HEADERS += streaming/video/ffmpeg-renderers/dxutil.h
}
win32:!winrt {
    message(DXVA2 and D3D11VA renderers selected)

    SOURCES += \
        streaming/video/ffmpeg-renderers/dxva2.cpp \
        streaming/video/ffmpeg-renderers/d3d11va.cpp \
        streaming/video/ffmpeg-renderers/d3d11composition.cpp \
        streaming/video/ffmpeg-renderers/d3d11pyrowave.cpp \
        streaming/video/ffmpeg-renderers/pacer/dxvsyncsource.cpp

    HEADERS += \
        streaming/video/ffmpeg-renderers/dxva2.h \
        streaming/video/ffmpeg-renderers/d3d11va.h \
        streaming/video/ffmpeg-renderers/d3d11composition.h \
        streaming/video/ffmpeg-renderers/d3d11pyrowave.h \
        streaming/video/pyrowave/pyrowavesurfaces.h \
        streaming/video/ffmpeg-renderers/presentationclock.h \
        streaming/video/ffmpeg-renderers/dxgipresent.h \
        streaming/video/ffmpeg-renderers/d3d11fencewait.h \
        streaming/video/ffmpeg-renderers/d3d11bindpolicy.h \
        streaming/video/ffmpeg-renderers/pacer/dxvsyncsource.h
}
macx {
    message(VideoToolbox renderer selected)

    SOURCES += \
        streaming/video/ffmpeg-renderers/vt_base.mm \
        streaming/video/ffmpeg-renderers/vt_avsamplelayer.mm \
        streaming/video/ffmpeg-renderers/vt_metal.mm

    HEADERS += \
        streaming/video/ffmpeg-renderers/vt.h
}
discord-rpc {
    message(Discord integration enabled)

    LIBS += -ldiscord-rpc
    DEFINES += HAVE_DISCORD
}
embedded {
    message(Embedded build)

    DEFINES += EMBEDDED_BUILD
}
glslow {
    message(GL slow build)

    DEFINES += GL_IS_SLOW
}
vkslow {
    message(Vulkan slow build)

    DEFINES += VULKAN_IS_SLOW
}
gpuslow {
    message(GPU slow build)

    DEFINES += GL_IS_SLOW VULKAN_IS_SLOW
}
wayland {
    message(Wayland extensions enabled)

    DEFINES += HAS_WAYLAND
    SOURCES += streaming/video/ffmpeg-renderers/pacer/waylandvsyncsource.cpp
    HEADERS += streaming/video/ffmpeg-renderers/pacer/waylandvsyncsource.h
}

# PyroWave (6.4.0, from Nonary's vrr18): the codec decodes in Vulkan into D3D11 surfaces it
# shares with the renderer. The library is the pyrowave/ subproject (see moonlight-qt.pro,
# whose condition must match this one). Nonary's Linux branch (libplacebo) is not taken.
win32:!winrt:contains(QT_ARCH, x86_64):!disable-pyrowave {
    message(PyroWave decoder enabled)
    CONFIG += pyrowave
}
pyrowave {
    DEFINES += HAVE_PYROWAVE

    SOURCES += \
        streaming/video/pyrowave/pyrowavedecoder.cpp \
        streaming/video/pyrowave/pyrowaveframing.cpp
    HEADERS += \
        streaming/video/pyrowave/pyrowavedecoder.h \
        streaming/video/pyrowave/pyrowaveframing.h \
        streaming/video/pyrowave/pyrowavesurfaces.h

    # Only pyrowave.h is included from the vendored tree
    INCLUDEPATH += $$PWD/../pyrowave/pyrowave

    win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../pyrowave/release/ -lpyrowave
    else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../pyrowave/debug/ -lpyrowave
    win32: LIBS += -luser32
}

RESOURCES += \
    resources.qrc \
    qml.qrc


# Additional import path used to resolve QML modules in Qt Creator's code model
QML_IMPORT_PATH =

# Additional import path used to resolve QML modules just for Qt Quick Designer
QML_DESIGNER_IMPORT_PATH =

win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../moonlight-common-c/release/ -lmoonlight-common-c
else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../moonlight-common-c/debug/ -lmoonlight-common-c
else:unix: LIBS += -L$$OUT_PWD/../moonlight-common-c/ -lmoonlight-common-c

INCLUDEPATH += $$PWD/../moonlight-common-c/moonlight-common-c/src
DEPENDPATH += $$PWD/../moonlight-common-c/moonlight-common-c/src

win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../qmdnsengine/release/ -lqmdnsengine
else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../qmdnsengine/debug/ -lqmdnsengine
else:unix: LIBS += -L$$OUT_PWD/../qmdnsengine/ -lqmdnsengine

INCLUDEPATH += $$PWD/../qmdnsengine/qmdnsengine/src/include $$PWD/../qmdnsengine
DEPENDPATH += $$PWD/../qmdnsengine/qmdnsengine/src/include $$PWD/../qmdnsengine

win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../h264bitstream/release/ -lh264bitstream
else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../h264bitstream/debug/ -lh264bitstream
else:unix: LIBS += -L$$OUT_PWD/../h264bitstream/ -lh264bitstream

INCLUDEPATH += $$PWD/../h264bitstream
DEPENDPATH += $$PWD/../h264bitstream

!winrt {
    win32:CONFIG(release, debug|release): LIBS += -L$$OUT_PWD/../AntiHooking/release/ -lAntiHooking
    else:win32:CONFIG(debug, debug|release): LIBS += -L$$OUT_PWD/../AntiHooking/debug/ -lAntiHooking

    INCLUDEPATH += $$PWD/../AntiHooking
    DEPENDPATH += $$PWD/../AntiHooking
}

unix:!macx: {
    isEmpty(PREFIX) {
        PREFIX = /usr/local
    }
    isEmpty(BINDIR) {
        BINDIR = bin
    }
    isEmpty(DATADIR) {
        DATADIR = share
    }

    target.path = $$PREFIX/$$BINDIR/

    desktop.files = deploy/linux/com.moonlight_stream.Moonlight.desktop
    desktop.path = $$PREFIX/$$DATADIR/applications/

    icons.files = res/moonlight.svg
    icons.path = $$PREFIX/$$DATADIR/icons/hicolor/scalable/apps/

    appstream.files = deploy/linux/com.moonlight_stream.Moonlight.appdata.xml
    appstream.path = $$PREFIX/$$DATADIR/metainfo/

    INSTALLS += target desktop icons appstream
}
win32 {
    RC_ICONS = streamlight.ico
    QMAKE_TARGET_COMPANY = FoggyBytes
    QMAKE_TARGET_DESCRIPTION = StreamLight - A Moonlight Fork
    QMAKE_TARGET_PRODUCT = StreamLight

    CONFIG -= embed_manifest_exe
    QMAKE_LFLAGS += /MANIFEST:embed /MANIFESTINPUT:$${PWD}/Moonlight.exe.manifest
    QMAKE_LFLAGS += /ignore:4291
}
macx {
    # Create Info.plist in object dir with the correct version string
    system(cp $$PWD/Info.plist $$OUT_PWD/Info.plist)
    system(sed -i -e 's/VERSION/$$cat(version.txt)/g' $$OUT_PWD/Info.plist)

    QMAKE_INFO_PLIST = $$OUT_PWD/Info.plist

    APP_BUNDLE_RESOURCES.files = moonlight.icns
    APP_BUNDLE_RESOURCES.path = Contents/Resources

    APP_BUNDLE_PLIST.files = $$OUT_PWD/Info.plist
    APP_BUNDLE_PLIST.path = Contents

    QMAKE_BUNDLE_DATA += APP_BUNDLE_RESOURCES APP_BUNDLE_PLIST

    !disable-prebuilts {
        APP_BUNDLE_FRAMEWORKS.files = $$files(../libs/mac/Frameworks/*.framework, true) $$files(../libs/mac/lib/*.dylib, true)
        APP_BUNDLE_FRAMEWORKS.path = Contents/Frameworks

        QMAKE_BUNDLE_DATA += APP_BUNDLE_FRAMEWORKS

        QMAKE_RPATHDIR += @executable_path/../Frameworks
    }
}

VERSION = "$$cat(version.txt)"
DEFINES += VERSION_STR=\\\"$$cat(version.txt)\\\"

# ⚠️ VERSION_STR arrives as a -D, which jom cannot see change: after bumping
# version.txt, delete release\main.obj, release\systemproperties.obj and
# release\appupdate.obj (or clean-build), or the app keeps printing the old
# number out of stale objects. The exe's FileVersion updates either way, so it
# is not a valid check — read the string out of systemproperties.obj instead.
#
# Those three are the whole list: main.cpp, backend/systemproperties.cpp and
# backend/appupdate.cpp are the only compiled files that use VERSION_STR. A
# stale appupdate.obj is the quieter failure of the three: the version shown is
# right, while the self-update compares against the old one and offers (or
# hides) the wrong update. This comment also named
# release\autoupdatechecker.obj until 07/09/2026, and that object cannot exist —
# backend/autoupdatechecker.cpp is not in SOURCES, does not appear in the
# generated Makefile, and nothing includes its header. The file is in the tree
# but no build compiles it.
