#include <QGuiApplication>
#include <QScreen>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQmlContext>
#include <QIcon>
#include <QQuickStyle>
#include <QMutex>
#include <QtDebug>
#include <QNetworkProxyFactory>
#include <QPalette>
#include <QFont>
#include <QCursor>
#include <QElapsedTimer>
#include <QTemporaryFile>
#include <QRegularExpression>
#include <QTimer>
#include <QWindow>

#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <signal.h>
#endif

// Don't let SDL hook our main function, since Qt is already
// doing the same thing. This needs to be before any headers
// that might include SDL.h themselves.
#define SDL_MAIN_HANDLED
#include "SDL_compat.h"

#ifdef HAVE_FFMPEG
#include "streaming/video/ffmpeg.h"
#endif

#if defined(Q_OS_WIN32)
#include "antihookingprotection.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <dxgi1_6.h>
#elif defined(Q_OS_LINUX)
#include <openssl/ssl.h>
#endif

#include "cli/listapps.h"
#include "cli/quitstream.h"
#include "cli/startstream.h"
#include "cli/pair.h"
#include "cli/commandlineparser.h"
#include "singleinstance.h"
#include "path.h"
#include "logfile.h"
#include "backend/logsandcache.h"
#include "backend/gameart.h"
#include "backend/steamartwork.h"
#include "backend/signinlaunch.h"
#include "backend/tvlink.h"
#include "backend/pyrowavetest.h"
#include "backend/devgrab.h"
#include "storereset.h"
#include "utils.h"
#include "gui/computermodel.h"
#include "gui/appmodel.h"
#include "backend/computermanager.h"
#include "backend/systemproperties.h"
#include "backend/appupdate.h"
#include "streaming/session.h"
#include "settings/streamingpreferences.h"
#include "settings/shortcutmanager.h"
#include "settings/theme.h"
#include "settings/inputhints.h"
#include "backend/powerstatus.h"
#include "backend/windowmove.h"
#include "backend/windowchrome.h"
#include "backend/uisound.h"
#include "backend/gradientimage.h"
#include "gui/sdlgamepadkeynavigation.h"
#include "XboxTileArtwork.h"
#include "TailscaleManager.h"
#include "windowsvblankvirtualization.h"

#if defined(Q_OS_WIN32)
#define IS_UNSPECIFIED_HANDLE(x) ((x) == INVALID_HANDLE_VALUE || (x) == NULL)

// Log to file or console dynamically for Windows builds
#define LOG_TO_FILE
#elif !defined(QT_DEBUG) && defined(Q_OS_DARWIN)
// Log to file for release Mac builds
#define LOG_TO_FILE
#else
// Log to console for debug Mac builds
#endif

// StreamUtils::setAsyncLogging() exposes control of this to the Session
// class to enable async logging once the stream has started.
//
// FIXME: Clean this up
QAtomicInt g_AsyncLoggingEnabled;

static QElapsedTimer s_LoggerTime;
static QTextStream s_LoggerStream(stderr);
static QThreadPool s_LoggerThread;
static QMutex s_SyncLoggerMutex;
static bool s_SuppressVerboseOutput;
static QRegularExpression k_RikeyRegex("&rikey=\\w+");
static QRegularExpression k_RikeyIdRegex("&rikeyid=[\\d-]+");
#ifdef LOG_TO_FILE
// Max log file size of 10 MB
static const uint64_t k_MaxLogSizeBytes = 10 * 1024 * 1024;
static QAtomicInteger<uint64_t> s_LogBytesWritten = 0;
static QFile* s_LoggerFile;
#endif

#ifdef HAVE_DRM_MASTER_HOOKS
extern "C" bool g_DisableDrmHooks;
#endif

class LoggerTask : public QRunnable
{
public:
    LoggerTask(const QString& msg) : m_Msg(msg)
    {
        setAutoDelete(true);
    }

    void run() override
    {
        // QTextStream is not thread-safe, so we must lock. This will generally
        // only contend in synchronous logging mode or during a transition
        // between synchronous and asynchronous. Asynchronous won't contend in
        // the common case because we only have a single logging thread.
        QMutexLocker locker(&s_SyncLoggerMutex);
        s_LoggerStream << m_Msg;
        s_LoggerStream.flush();
    }

private:
    QString m_Msg;
};

void logToLoggerStream(QString& message)
{
#if defined(QT_DEBUG) && defined(Q_OS_WIN32)
    // Output log messages to a debugger if attached
    if (IsDebuggerPresent()) {
        thread_local QString lineBuffer;
        lineBuffer += message;
        if (message.endsWith('\n')) {
            OutputDebugStringW(lineBuffer.toStdWString().c_str());
            lineBuffer.clear();
        }
    }
#endif

    // Strip session encryption keys and IVs from the logs
    message.replace(k_RikeyRegex, "&rikey=REDACTED");
    message.replace(k_RikeyIdRegex, "&rikeyid=REDACTED");

#ifdef LOG_TO_FILE
    auto oldLogSize = s_LogBytesWritten.fetchAndAddRelaxed(message.size());
    if (oldLogSize >= k_MaxLogSizeBytes) {
        return;
    }
    else if (oldLogSize >= k_MaxLogSizeBytes - message.size()) {
        // Write one final message
        message = "Log size limit reached!";
    }
#endif

    if (g_AsyncLoggingEnabled) {
        // Queue the log message to be written asynchronously
        s_LoggerThread.start(new LoggerTask(message));
    }
    else {
        // Log the message immediately
        LoggerTask(message).run();
    }
}

QString LogFile::currentPath()
{
#ifdef LOG_TO_FILE
    QMutexLocker locker(&s_SyncLoggerMutex);
    return s_LoggerFile != nullptr ? s_LoggerFile->fileName() : QString();
#else
    return QString();
#endif
}

bool LogFile::continueIn(const QString& dir)
{
#ifdef LOG_TO_FILE
    if (s_LoggerFile == nullptr) {
        // stderr was redirected at launch: there is no file of ours to move
        return false;
    }

    QString name = QString("StreamLight-%1.log").arg(QDateTime::currentSecsSinceEpoch());
    for (int i = 1; QFile::exists(QDir(dir).filePath(name)); i++) {
        name = QString("StreamLight-%1-%2.log").arg(QDateTime::currentSecsSinceEpoch()).arg(i);
    }
    auto* newFile = new QFile(QDir(dir).filePath(name));
    if (!newFile->open(QIODevice::WriteOnly | QIODevice::Text)) {
        delete newFile;
        return false;
    }

    QString oldName;
    {
        // The stream is swapped under the lock every writer takes (LoggerTask), so no line is
        // split between the two files and none is written to a closed one, async or not.
        QMutexLocker locker(&s_SyncLoggerMutex);
        oldName = s_LoggerFile->fileName();
        s_LoggerStream << "The log continues in " << QDir::toNativeSeparators(newFile->fileName()) << "\n";
        s_LoggerStream.flush();
        s_LoggerStream.setDevice(newFile);
        s_LoggerFile->close();
        delete s_LoggerFile;
        s_LoggerFile = newFile;
        s_LogBytesWritten = 0;
    }

    qInfo() << "Log continued from" << QDir::toNativeSeparators(oldName);
    return true;
#else
    Q_UNUSED(dir);
    return false;
#endif
}

void sdlLogToDiskHandler(void*, int category, SDL_LogPriority priority, const char* message)
{
    QString priorityTxt;

    switch (priority) {
    case SDL_LOG_PRIORITY_VERBOSE:
        if (s_SuppressVerboseOutput) {
            return;
        }
        priorityTxt = "Verbose";
        break;
    case SDL_LOG_PRIORITY_DEBUG:
        if (s_SuppressVerboseOutput) {
            return;
        }
        priorityTxt = "Debug";
        break;
    case SDL_LOG_PRIORITY_INFO:
        if (s_SuppressVerboseOutput) {
            return;
        }
        priorityTxt = "Info";
        break;
    case SDL_LOG_PRIORITY_WARN:
        if (s_SuppressVerboseOutput) {
            return;
        }
        priorityTxt = "Warn";
        break;
    case SDL_LOG_PRIORITY_ERROR:
        priorityTxt = "Error";
        break;
    case SDL_LOG_PRIORITY_CRITICAL:
        priorityTxt = "Critical";
        break;
    default:
        priorityTxt = "Unknown";
        break;
    }

    QTime logTime = QTime::fromMSecsSinceStartOfDay(s_LoggerTime.elapsed());
    QString txt = QString("%1 - SDL %2 (%3): %4\n").arg(logTime.toString()).arg(priorityTxt).arg(category).arg(message);

    logToLoggerStream(txt);
}

void qtLogToDiskHandler(QtMsgType type, const QMessageLogContext&, const QString& msg)
{
    QString typeTxt;

    switch (type) {
    case QtDebugMsg:
        if (s_SuppressVerboseOutput) {
            return;
        }
        typeTxt = "Debug";
        break;
    case QtInfoMsg:
        if (s_SuppressVerboseOutput) {
            return;
        }
        typeTxt = "Info";
        break;
    case QtWarningMsg:
        if (s_SuppressVerboseOutput) {
            return;
        }
        typeTxt = "Warning";
        break;
    case QtCriticalMsg:
        typeTxt = "Critical";
        break;
    case QtFatalMsg:
        typeTxt = "Fatal";
        break;
    }

    QTime logTime = QTime::fromMSecsSinceStartOfDay(s_LoggerTime.elapsed());
    QString txt = QString("%1 - Qt %2: %3\n").arg(logTime.toString()).arg(typeTxt).arg(msg);

    logToLoggerStream(txt);
}

#ifdef HAVE_FFMPEG

void ffmpegLogToDiskHandler(void* ptr, int level, const char* fmt, va_list vl)
{
    char lineBuffer[1024];
    static int printPrefix = 1;

    if ((level & 0xFF) > av_log_get_level()) {
        return;
    }
    else if ((level & 0xFF) > AV_LOG_WARNING && s_SuppressVerboseOutput) {
        return;
    }

    // We need to use the *previous* printPrefix value to determine whether to
    // print the prefix this time. av_log_format_line() will set the printPrefix
    // value to indicate whether the prefix should be printed *next time*.
    bool shouldPrefixThisMessage = printPrefix != 0;

    av_log_format_line(ptr, level, fmt, vl, lineBuffer, sizeof(lineBuffer), &printPrefix);

    if (shouldPrefixThisMessage) {
        QTime logTime = QTime::fromMSecsSinceStartOfDay(s_LoggerTime.elapsed());
        QString txt = QString("%1 - FFmpeg: %2").arg(logTime.toString()).arg(lineBuffer);
        logToLoggerStream(txt);
    }
    else {
        QString txt = QString(lineBuffer);
        logToLoggerStream(txt);
    }
}

#endif

#ifdef Q_OS_WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <DbgHelp.h>

static UINT s_HitUnhandledException = 0;

LONG WINAPI UnhandledExceptionHandler(struct _EXCEPTION_POINTERS *ExceptionInfo)
{
    // Only write a dump for the first unhandled exception
    if (InterlockedCompareExchange(&s_HitUnhandledException, 1, 0) != 0) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    WCHAR dmpFileName[MAX_PATH];
    swprintf_s(dmpFileName, L"%ls\\StreamLight-%I64u.dmp",
               (PWCHAR)QDir::toNativeSeparators(Path::getLogDir()).utf16(), QDateTime::currentSecsSinceEpoch());
    QString qDmpFileName = QString::fromUtf16((const char16_t*)dmpFileName);
    HANDLE dumpHandle = CreateFileW(dmpFileName, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dumpHandle != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info;

        info.ThreadId = GetCurrentThreadId();
        info.ExceptionPointers = ExceptionInfo;
        info.ClientPointers = FALSE;

        DWORD typeFlags = MiniDumpWithIndirectlyReferencedMemory |
                MiniDumpIgnoreInaccessibleMemory |
                MiniDumpWithUnloadedModules |
                MiniDumpWithThreadInfo;

        if (MiniDumpWriteDump(GetCurrentProcess(),
                               GetCurrentProcessId(),
                               dumpHandle,
                               (MINIDUMP_TYPE)typeFlags,
                               &info,
                               nullptr,
                               nullptr)) {
            qCritical() << "Unhandled exception! Minidump written to:" << qDmpFileName;
        }
        else {
            qCritical() << "Unhandled exception! Failed to write dump:" << GetLastError();
        }

        CloseHandle(dumpHandle);
    }
    else {
        qCritical() << "Unhandled exception! Failed to open dump file:" << qDmpFileName << "with error" << GetLastError();
    }

    // Sleep for a moment to allow the logging thread to finish up before crashing
    if (g_AsyncLoggingEnabled) {
        Sleep(500);
    }

    // Let the program crash and WER collect a dump
    return EXCEPTION_CONTINUE_SEARCH;
}

#endif

#ifdef Q_OS_UNIX

static int signalFds[2];

void handleSignal(int sig)
{
    send(signalFds[0], &sig, sizeof(sig), 0);
}

int SDLCALL signalHandlerThread(void* data)
{
    Q_UNUSED(data);

    Session* lastSession = nullptr;
    bool requestedQuit = false;

    int sig;
    while (recv(signalFds[1], &sig, sizeof(sig), MSG_WAITALL) == sizeof(sig)) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Received signal: %d", sig);

        Session* session;
        switch (sig) {
        case SIGINT:
        case SIGTERM:
            // Check if we have an active streaming session
            session = Session::get();
            if (session != nullptr) {
                // Exit immediately if we haven't changed state since last attempt
                if (session == lastSession || requestedQuit) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Exiting immediately on second signal");
                    _Exit(1);
                }

                if (sig == SIGTERM) {
                    // If this is a SIGTERM, set the flag to quit
                    session->setShouldExit();
                    requestedQuit = true;
                }

                // Stop the streaming session
                session->interrupt();
                lastSession = session;
            }
            else {
                // Exit immediately if we haven't changed state since last attempt
                if (requestedQuit) {
                    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Exiting immediately on second signal");
                    _Exit(1);
                }

                // If we're not streaming, we'll close the whole app
                QCoreApplication::instance()->quit();
                requestedQuit = true;
            }
            break;

        default:
            Q_UNREACHABLE();
        }
    }

    return 0;
}

void configureSignalHandlers()
{
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, signalFds) == -1) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "socketpair() failed: %d",
                     errno);
        return;
    }

    // Create a thread to handle our signals safely outside of signal context
    SDL_Thread* thread = SDL_CreateThread(signalHandlerThread, "Signal Handler", nullptr);
    SDL_DetachThread(thread);

    struct sigaction sa = {};
    sa.sa_handler = handleSignal;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
}

#endif

/*
 * ⚠️ 8.5.0: the window laid out again for the screen it is on now, when that screen has changed
 * under it. At a sign-in on the SER9 (05/11/2026) the TV came up a second after the window was
 * created on Windows' fallback display (640x480 at 100 %), as 1920x1080 at 200 % — and the
 * window stayed sized for the old screen: twice the TV, only its top-left quarter on it. Its
 * state (maximised, full screen) is applied again, so Windows and Qt size it afresh. Nothing is
 * done when it already fits, and nothing while it is hidden (a stream).
 */
static void refitWindowToScreen(QWindow* win)
{
    if (win == nullptr || !win->isVisible()) {
        return;
    }
    QScreen* screen = win->screen();
    if (screen == nullptr) {
        return;
    }
    const QWindow::Visibility state = win->visibility();
    const QRect geometry = win->geometry();
    const QRect target = state == QWindow::FullScreen ? screen->geometry() : screen->availableGeometry();
    // A maximised frameless window hangs a few pixels off its work area (windowchrome.cpp).
    const int slack = 24;
    const bool fits = geometry.width() <= target.width() + slack && geometry.height() <= target.height() + slack
                      && (state == QWindow::Windowed
                          || (geometry.width() >= target.width() - slack && geometry.height() >= target.height() - slack));
    qInfo() << "[screen] window on" << screen->name() << "at" << win->devicePixelRatio() << "x:" << geometry
            << "for" << target << (fits ? "— fits" : "— laid out again");
    if (fits) {
        return;
    }
    if (state == QWindow::Maximized) {
        win->showNormal();
        QTimer::singleShot(0, win, [win]() { win->showMaximized(); });
        // 8.6.1 (#52): the same pass through the normal state as after a stream; look after it.
        WindowChrome::get()->settle(state, QStringLiteral("after a screen change"));
    }
    else if (state == QWindow::FullScreen) {
        win->showNormal();
        QTimer::singleShot(0, win, [win]() { win->showFullScreen(); });
        WindowChrome::get()->settle(state, QStringLiteral("after a screen change"));
    }
    else if (state == QWindow::Windowed) {
        QRect inside(target.topLeft(), geometry.size().boundedTo(target.size()));
        inside.moveCenter(target.center());
        win->setGeometry(inside);
    }
}

int main(int argc, char *argv[])
{
    // Installer hook: the Inno Setup post-install [Run] step invokes
    //   StreamLight.exe --register-xbox-tile
    // when the user opts in (default ON) to seed the Xbox app "My Apps"
    // entry with branded tile artwork. We handle this BEFORE constructing
    // QGuiApplication / SDL so the call is fast (~50 ms), runs hidden, and
    // doesn't initialise the full app pipeline.
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--register-xbox-tile") == 0) {
            QCoreApplication coreApp(argc, argv);
            QCoreApplication::setApplicationName("StreamLight");
            XboxTileArtwork::registerEntry();
            return 0;
        }
    }

    SDL_SetMainReady();

    // Set the app version for the QCommandLineParser's showVersion() command
    QCoreApplication::setApplicationVersion(VERSION_STR);

    // Set these here to allow us to use the default QSettings constructor.
    // These also ensure that our cache directory is named correctly. As such,
    // it is critical that these be called before Path::initialize().
    //
    // ═════════════════════════════════════════════════════════════════════════
    // ⚠️ THIS IS NOT MOONLIGHT'S STORE, AND THAT IS THE WHOLE POINT (5.4.0).
    //
    // Until 5.3.0 these three lines named Moonlight exactly — organization
    // "Moonlight Game Streaming Project", application "Moonlight" — so an
    // installation of Moonlight and an installation of StreamLight shared ONE
    // settings store and ONE cache directory. That is not a cosmetic overlap:
    //
    //   · 31 preference keys are identical in name and meaning between the two
    //     (width, height, fps, bitrate, vsync, windowmode, videocfg, videodec,
    //     audiocfg, hdr, yuv444, packetsize, framepacing, …), so each app
    //     silently rewrote the other's stream settings;
    //
    //   · worse, ComputerManager's flush does settings.remove(SER_HOSTS) and
    //     rewrites the array from scratch — upstream code, present in both. So
    //     every time Moonlight saved, it DROPPED every per-host field only this
    //     fork knows: tailscaleaddress/port, stageimage, stageseed, stagefrom,
    //     stageto, streamtweakenabled, addresspinned, aliassuffix. One-way
    //     damage, and the likeliest explanation for hosts that kept losing
    //     their Tailscale endpoint.
    //
    // Deliberately NOT migrated: the old store is left exactly where it is and
    // is never written to, so Moonlight keeps its own data and a downgrade to
    // 5.3.0 still finds everything. StreamLight starts clean — settings AND
    // identity — which means paired hosts have to be paired again once. That
    // cost was accepted knowingly (see changelog 5.4.0); StoreReset below is
    // what tells the user it happened.
    // ═════════════════════════════════════════════════════════════════════════
    QCoreApplication::setOrganizationName("FoggyBytes");
    QCoreApplication::setOrganizationDomain("foggybytes.dev");
    QCoreApplication::setApplicationName("StreamLight");

    if (QFile(QDir::currentPath() + "/portable.dat").exists()) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, QDir::currentPath());

        // Initialize paths for portable mode
        Path::initialize(true);
    }
    else {
        // Initialize paths for standard installation
        Path::initialize(false);
    }

    // Decide, once, whether this launch is the first one on our own store after an
    // upgrade from a build that shared Moonlight's. ⚠️ Has to be here and not earlier:
    // in portable mode the probe resolves through the format and path set just above,
    // and running before them reads the registry instead of the INI next to the exe.
    // It is also read-only against the old store — see storereset.h.
    StoreReset::probe();

    // Override the default QML cache directory with the one we chose
    if (qEnvironmentVariableIsEmpty("QML_DISK_CACHE_PATH")) {
        qputenv("QML_DISK_CACHE_PATH", Path::getQmlCacheDir().toUtf8());
    }

#ifdef Q_OS_WIN32
    // Grab the original std handles before we potentially redirect them later
    HANDLE oldConOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE oldConErr = GetStdHandle(STD_ERROR_HANDLE);
#endif

#ifdef LOG_TO_FILE
    QDir tempDir(Path::getLogDir());

#ifdef Q_OS_WIN32
    // Only log to a file if the user didn't redirect stderr somewhere else
    if (IS_UNSPECIFIED_HANDLE(oldConErr))
#endif
    {
        s_LoggerFile = new QFile(tempDir.filePath(QString("StreamLight-%1.log").arg(QDateTime::currentSecsSinceEpoch())));
        if (s_LoggerFile->open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream(stderr) << "Redirecting log output to " << s_LoggerFile->fileName() << Qt::endl;
            s_LoggerStream.setDevice(s_LoggerFile);
        }
    }
#endif

    // Serialize log messages on a single thread
    s_LoggerThread.setMaxThreadCount(1);
    s_LoggerTime.start();

    // Register our logger with all libraries
#if SDL_VERSION_ATLEAST(3, 0, 0)
    SDL_SetLogOutputFunction(sdlLogToDiskHandler, nullptr);
#else
    SDL_LogOutputFunction oldSdlLogFn;
    void* oldSdlLogUserdata;
    SDL_LogGetOutputFunction(&oldSdlLogFn, &oldSdlLogUserdata);
    SDL_LogSetOutputFunction(sdlLogToDiskHandler, nullptr);
#endif
    qInstallMessageHandler(qtLogToDiskHandler);
#ifdef HAVE_FFMPEG
    av_log_set_callback(ffmpegLogToDiskHandler);
#endif

#ifdef Q_OS_WIN32
    // Create a crash dump when we crash on Windows
    SetUnhandledExceptionFilter(UnhandledExceptionHandler);
#endif

#if defined(Q_OS_WIN32)
    // Force AntiHooking.dll to be statically imported and loaded
    // by ntdll on Win32 platforms by calling a dummy function.
    AntiHookingDummyImport();
#elif defined(APP_IMAGE)
    // Force libssl.so to be directly linked to our binary, so
    // linuxdeployqt can find it and include it in our AppImage.
    // QtNetwork will pull it in via dlopen().
    SSL_free(nullptr);
#endif

    // We keep this at function scope to ensure it stays around while we're running,
    // because the Qt QPA will need to read it. Since the temporary file is only
    // created when open() is called, this doesn't do any harm for other platforms.
    QTemporaryFile eglfsConfigFile;

    // Avoid using High DPI on EGLFS. It breaks font rendering.
    // https://bugreports.qt.io/browse/QTBUG-64377
    //
    // NB: We can't use QGuiApplication::platformName() here because it is only
    // set once the QGuiApplication is created, which is too late to enable High DPI :(
    if (WMUtils::isRunningWindowManager()) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        // Enable High DPI support on Qt 5.x. It is always enabled on Qt 6.0
        QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
        // Enable fractional High DPI scaling on Qt 5.14 and later
        QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif
    }
    else {
#ifndef STEAM_LINK
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
            qInfo() << "Unable to detect Wayland or X11, so EGLFS will be used by default. Set QT_QPA_PLATFORM to override this.";
            qputenv("QT_QPA_PLATFORM", "eglfs");

            if (!qEnvironmentVariableIsSet("QT_QPA_EGLFS_ALWAYS_SET_MODE")) {
                qInfo() << "Setting display mode by default. Set QT_QPA_EGLFS_ALWAYS_SET_MODE=0 to override this.";

                // The UI doesn't appear on RetroPie without this option.
                qputenv("QT_QPA_EGLFS_ALWAYS_SET_MODE", "1");
            }

            if (!QFile("/dev/dri").exists()) {
                qWarning() << "Unable to find a KMSDRM display device!";
                qWarning() << "On the Raspberry Pi, you must enable the 'fake KMS' driver in raspi-config to use Moonlight outside of the GUI environment.";
            }
            else if (!qEnvironmentVariableIsSet("QT_QPA_EGLFS_KMS_CONFIG")) {
                // HACK: Remove this when Qt is fixed to properly check for display support before picking a card
                QString cardOverride = WMUtils::getDrmCardOverride();
                if (!cardOverride.isEmpty()) {
                    if (eglfsConfigFile.open()) {
                        qInfo() << "Overriding default Qt EGLFS card selection to" << cardOverride;
                        QTextStream(&eglfsConfigFile) << "{ \"device\": \"" << cardOverride << "\" }";
                        qputenv("QT_QPA_EGLFS_KMS_CONFIG", eglfsConfigFile.fileName().toUtf8());
                        eglfsConfigFile.close();
                    }
                }
            }
        }

        // EGLFS uses OpenGLES 2.0, so we will too. Some embedded platforms may not
        // even have working OpenGL implementations, so GLES is the only option.
        // See https://github.com/moonlight-stream/moonlight-qt/issues/868
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
#endif
    }

    bool forceGles;
    if (!Utils::getEnvironmentVariableOverride("FORCE_QT_GLES", &forceGles)) {
        forceGles = WMUtils::isRunningNvidiaProprietaryDriverX11() ||
                    !WMUtils::supportsDesktopGLWithEGL();
    }
    if (forceGles) {
        // The Nvidia proprietary driver causes Qt to render a black window when using
        // the default Desktop GL profile with EGL. AS a workaround, we default to
        // OpenGL ES when running on Nvidia on X11.
        // https://qt-project.atlassian.net/browse/QTBUG-106065
        QSurfaceFormat fmt;
        fmt.setRenderableType(QSurfaceFormat::OpenGLES);
        QSurfaceFormat::setDefaultFormat(fmt);
    }

    // Some ARM and RISC-V embedded devices don't have working GLX which can cause
    // SDL to fail to find a working OpenGL implementation at all. Let's force EGL
    // on all platforms for both SDL and Qt. This also avoids GLX-EGL interop issues
    // when trying to use EGL on the main thread after Qt uses GLX.
    SDL_SetHint(SDL_HINT_VIDEO_X11_FORCE_EGL, "1");
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");

#ifdef Q_OS_WIN32
    // Let us see the true VBlank rather than DWM's approximation. We do this here
    // because this API must be called before the first swapchain (which Qt will
    // create when the window is displayed). This is supported on Win11 22H2+.
    auto fnDXGIDisableVBlankVirtualization =
        (decltype(DXGIDisableVBlankVirtualization)*)GetProcAddress(GetModuleHandleW(L"dxgi.dll"),
                                                                   "DXGIDisableVBlankVirtualization");
    if (fnDXGIDisableVBlankVirtualization) {
        const HRESULT result = fnDXGIDisableVBlankVirtualization();
        WindowsVblankVirtualization::recordResult(
            static_cast<int64_t>(result));
    }
    else {
        WindowsVblankVirtualization::recordUnavailable();
    }
#endif

#ifdef Q_OS_MACOS
    // This avoids using the default keychain for SSL, which may cause
    // password prompts on macOS.
    qputenv("QT_SSL_USE_TEMPORARY_KEYCHAIN", "1");
#endif

#if defined(Q_OS_WIN32) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    if (!qEnvironmentVariableIsSet("QT_OPENGL")) {
        // On Windows, use ANGLE so we don't have to load OpenGL
        // user-mode drivers into our app. OGL drivers (especially Intel)
        // seem to crash Moonlight far more often than DirectX.
        qputenv("QT_OPENGL", "angle");
    }
#endif

#if !defined(Q_OS_WIN32) || QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    // Moonlight requires the non-threaded renderer because we depend
    // on being able to control the render thread by blocking in the
    // main thread (and pumping events from the main thread when needed).
    // That doesn't work with the threaded renderer which causes all
    // sorts of odd behavior depending on the platform.
    //
    // NB: Windows defaults to the "windows" non-threaded render loop on
    // Qt 5 and the threaded render loop on Qt 6.
    qputenv("QSG_RENDER_LOOP", "basic");
#endif

#if defined(Q_OS_DARWIN) && defined(QT_DEBUG)
    // Enable Metal valiation for debug builds
    qputenv("MTL_DEBUG_LAYER", "1");
    qputenv("MTL_SHADER_VALIDATION", "1");
#endif

    // We don't want system proxies to apply to us
    QNetworkProxyFactory::setUseSystemConfiguration(false);

    // Clear any default application proxy
    QNetworkProxy noProxy(QNetworkProxy::NoProxy);
    QNetworkProxy::setApplicationProxy(noProxy);

    // Register custom metatypes for use in signals
    qRegisterMetaType<NvApp>("NvApp");

    // Allow the display to sleep by default. We will manually use SDL_DisableScreenSaver()
    // and SDL_EnableScreenSaver() when appropriate. This hint must be set before
    // initializing the SDL video subsystem to have any effect.
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");

    // We use MMAL to render on Raspberry Pi, so we do not require DRM master.
    SDL_SetHint(SDL_HINT_KMSDRM_REQUIRE_DRM_MASTER, "0");

    // Use Direct3D 9Ex to avoid a deadlock caused by the D3D device being reset when
    // the user triggers a UAC prompt. This option controls the software/SDL renderer.
    // The DXVA2 renderer uses Direct3D 9Ex itself directly.
    SDL_SetHint(SDL_HINT_WINDOWS_USE_D3D9EX, "1");

    if (SDL_InitSubSystem(SDL_INIT_TIMER) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_TIMER) failed: %s",
                     SDL_GetError());
        return -1;
    }

#if defined(STEAM_LINK) || defined(Q_OS_WIN32)
    // Steam Link requires that we initialize video before creating our
    // QGuiApplication in order to configure the framebuffer correctly.
    //
    // We keep the video subsystem initialized on Windows because it's
    // much more costly to reinitialize than other platforms. It hurts
    // the settings page transition performance significantly.
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: %s",
                     SDL_GetError());
        return -1;
    }
#endif

    // Use atexit() to ensure SDL_Quit() is called. This avoids
    // racing with object destruction where SDL may be used.
    atexit(SDL_Quit);

    // Avoid the default behavior of changing the timer resolution to 1 ms.
    // We don't want this all the time that Moonlight is open. We will set
    // it manually when we start streaming.
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "0");

    // Disable minimize on focus loss by default. Users seem to want this off by default.
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");

    // SDL 2.0.12 changes the default behavior to use the button label rather than the button
    // position as most other software does. Set this back to 0 to stay consistent with prior
    // releases of Moonlight.
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");

    // Disable relative mouse scaling to renderer size or logical DPI. We want to send
    // the mouse motion exactly how it was given to us.
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SCALING, "0");

    // Set our app name for SDL to use with PulseAudio and PipeWire. This matches what we
    // provide as our app name to libsoundio too. On SDL 2.0.18+, SDL_APP_NAME is also used
    // for screensaver inhibitor reporting.
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_APP_NAME, "Moonlight");
    SDL_SetHint(SDL_HINT_APP_NAME, "Moonlight");

    // SDL will try to lock the mouse cursor on Wayland if it's not visible in order to
    // support applications that assume they can warp the cursor (which isn't possible
    // on Wayland). We don't want this behavior because it interferes with seamless mouse
    // mode when toggling between windowed and fullscreen modes by unexpectedly locking
    // the mouse cursor.
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_EMULATE_MOUSE_WARP, "0");

#ifdef QT_DEBUG
    // Allow thread naming using exceptions on debug builds. SDL doesn't use SEH
    // when throwing the exceptions, so we don't enable it for release builds out
    // of caution.
    SDL_SetHint(SDL_HINT_WINDOWS_DISABLE_THREAD_NAMING, "0");
#endif

    // Enable fast parameter checks on SDL 3.4.0+. We don't abuse the API by passing
    // incorrect objects, so we don't need additional expensive parameter checks.
    SDL_SetHint("SDL_INVALID_PARAM_CHECKS", "1");

    // Disable hotplug detection for SDL_GetKeyboards() and SDL_GetMice(). We don't
    // use this functionality and it can cause hangs when querying broken devices.
    SDL_SetHint("SDL_WINDOWS_DETECT_DEVICE_HOTPLUG", "0");

    QGuiApplication app(argc, argv);

    // The shared clipboard sends, at the start of a stream, only what was copied since the
    // last one — and before the first, since now (§79.6).
    ClipboardSync::captureBaseline();

    // 7.0.0: created here, before anything else installs an application event filter, so its
    // keyboard filter runs AFTER SdlGamepadKeyNavigation's and InputHints' (the last one
    // installed runs first) and never sounds a Steam echo they have already swallowed.
    UiSound::get();

    // 8.4.0: screens coming and going, for the log — a sign-in launch on the SER9 started on
    // Windows' fallback display and froze when the TV's came up (SignInLaunch::waitForDisplay).
    auto describeScreen = [](QScreen* screen) {
        return QStringLiteral("%1 %2x%3 @ %4 Hz").arg(screen->name()).arg(screen->size().width())
                .arg(screen->size().height()).arg(qRound(screen->refreshRate()));
    };
    QObject::connect(&app, &QGuiApplication::screenAdded, &app, [describeScreen](QScreen* screen) {
        qInfo() << "[screen] added:" << describeScreen(screen);
    });
    QObject::connect(&app, &QGuiApplication::screenRemoved, &app, [describeScreen](QScreen* screen) {
        qInfo() << "[screen] removed:" << describeScreen(screen);
    });
    QObject::connect(&app, &QGuiApplication::primaryScreenChanged, &app, [describeScreen](QScreen* screen) {
        if (screen != nullptr) qInfo() << "[screen] primary:" << describeScreen(screen);
    });

#ifdef Q_OS_UNIX
    // Register signal handlers to arbitrate between SDL and Qt.
    // NB: This has to be done after the QGuiApplication is constructed to
    // ensure Qt has already installed its VT signals before we override
    // some of them with our own.
    configureSignalHandlers();
#endif

#ifdef Q_OS_WIN32
    // If we don't have stdout or stderr handles (which will normally be the case
    // since we're a /SUBSYSTEM:WINDOWS app), attach to our parent console and use
    // that for stdout and stderr.
    //
    // If we do have stdout or stderr handles, that means the user has used standard
    // handle redirection. In that case, we don't want to override those handles.
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        // If we didn't have an old stdout/stderr handle, use the new CONOUT$ handle
        if (IS_UNSPECIFIED_HANDLE(oldConOut)) {
            FILE* fp;
            if (freopen_s(&fp, "CONOUT$", "w", stdout) == 0) {
                setvbuf(fp, NULL, _IONBF, 0);
            }
            else {
                freopen_s(&fp, "NUL", "w", stdout);
            }
        }
        if (IS_UNSPECIFIED_HANDLE(oldConErr)) {
            FILE* fp;
            if (freopen_s(&fp, "CONOUT$", "w", stderr) == 0) {
                setvbuf(fp, NULL, _IONBF, 0);
            }
            else {
                freopen_s(&fp, "NUL", "w", stderr);
            }
        }
    }
#endif

    GlobalCommandLineParser parser;
    GlobalCommandLineParser::ParseResult commandLineParserResult = parser.parse(app.arguments());
    switch (commandLineParserResult) {
    case GlobalCommandLineParser::ListRequested:
        // Don't log to the console since it will jumble the command output
        s_SuppressVerboseOutput = true;
        break;
    default:
        break;
    }

    // Enforce a single GUI instance. CLI subcommands (stream / quit / pair /
    // list) are one-shot and must remain re-entrant even while the GUI is up.
    SingleInstance* singleInstance = nullptr;
    if (commandLineParserResult == GlobalCommandLineParser::NormalStartRequested) {
        singleInstance = new SingleInstance(QStringLiteral("StreamLight-SingleInstance"), &app);
        if (!singleInstance->attach()) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Another StreamLight instance is already running; raising it and exiting.");

#ifdef LOG_TO_FILE
            // This launch only raised the running instance, and its log is that one line. Kept,
            // it would be the newest file in the folder — the one a user is told to attach —
            // while the log that matters is the running instance's (issue #39 was answered
            // with exactly this file). So it goes, after the same teardown as the end of
            // main(): our handlers out, the queue drained, then the file closed and removed.
#if SDL_VERSION_ATLEAST(3, 0, 0)
            SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
#else
            SDL_LogSetOutputFunction(oldSdlLogFn, oldSdlLogUserdata);
#endif
            qInstallMessageHandler(nullptr);
#ifdef HAVE_FFMPEG
            av_log_set_callback(av_log_default_callback);
#endif
            s_LoggerThread.waitForDone();
            if (s_LoggerFile != nullptr) {
                QMutexLocker locker(&s_SyncLoggerMutex);
                s_LoggerStream.flush();
                s_LoggerStream.setDevice(nullptr);
                s_LoggerFile->remove();
                delete s_LoggerFile;
                s_LoggerFile = nullptr;
            }
#endif
            return 0;
        }

        // Auto-start Tailscale before the host discovery layer comes up, so the
        // Tailscale VPN is available when StreamLight starts reaching out to
        // paired hosts via their Tailscale IPs. The preference is set in
        // Settings > Network. We launch unconditionally if not already running;
        // we never terminate it (the OFF toggle only affects the next launch).
        // Requires the official tailscale.com Windows installer.
        //
        // ⚠️ 8.4.0: started by the sign-in task (8.2.0), StreamLight runs ahead of Explorer, and a
        // Tailscale launched here found no taskbar for its icon and quit with an error. Then it
        // waits for the choice — SignInLaunch::release() starts it, and choosing the desktop
        // never does — and autoStart() waits for the taskbar in every case.
        StreamingPreferences* bootPrefs = StreamingPreferences::get();
        if (bootPrefs->tailscaleAutoStart
                && !app.arguments().contains(QString::fromLatin1(SignInLaunch::argument()))) {
            TailscaleManager::autoStart();
        }
    }

#ifdef LOG_TO_FILE
    // Prune the oldest existing logs if there are more than 10. After the single-instance
    // check, not before: a launch that only raises the running instance discards its own
    // log above, and it must not cost an older one on the way out.
    QStringList existingLogNames = tempDir.entryList(QStringList("StreamLight-*.log"), QDir::NoFilter, QDir::SortFlag::Time);
    for (int i = 10; i < existingLogNames.size(); i++) {
        qInfo() << "Removing old log file:" << existingLogNames.at(i);
        QFile(tempDir.filePath(existingLogNames.at(i))).remove();
    }
#endif

    // 8.5.0: the TV service's log, copied next to ours as StreamLightService.log. A few seconds
    // in, so a launch at sign-in already finds the boot's lines (the TV turned on, Fast Startup).
    QTimer::singleShot(3000, &app, [] { LogsAndCache::copyServiceLog(); });
    // And on the way out: a launch at sign-in that picks the desktop closes in under a second,
    // before the timer — on the SER9 (05/11/2026) the copy then stayed one boot behind.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [] { LogsAndCache::copyServiceLog(); });

    SDL_version compileVersion;
    SDL_VERSION(&compileVersion);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Compiled with SDL %d.%d.%d",
                compileVersion.major, compileVersion.minor, compileVersion.patch);

    SDL_version runtimeVersion;
    SDL_GetVersion(&runtimeVersion);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Running with SDL %d.%d.%d",
                runtimeVersion.major, runtimeVersion.minor, runtimeVersion.patch);

    // Trickily declare the translation for dialog buttons
    QCoreApplication::translate("QPlatformTheme", "&Yes");
    QCoreApplication::translate("QPlatformTheme", "&No");
    QCoreApplication::translate("QPlatformTheme", "OK");
    QCoreApplication::translate("QPlatformTheme", "Help");
    QCoreApplication::translate("QPlatformTheme", "Cancel");

    // After the QGuiApplication is created, the platform stuff will be initialized
    // and we can set the SDL video driver to match Qt.
    if (QGuiApplication::platformName() == "xcb") {
        if (WMUtils::isRunningWayland()) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Detected XWayland. This will probably break hardware decoding! Try running with QT_QPA_PLATFORM=wayland or switch to X11.");
        }
        qputenv("SDL_VIDEODRIVER", "x11");
    }
    else if (QGuiApplication::platformName().startsWith("wayland")) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Detected Wayland");
        qputenv("SDL_VIDEODRIVER", "wayland");
    }
#ifndef STEAM_LINK
    // Force use of the KMSDRM backend for SDL when using Qt platform plugins
    // that directly draw to the display without a windowing system.
    else if (QGuiApplication::platformName() == "eglfs" || QGuiApplication::platformName() == "linuxfb") {
        qputenv("SDL_VIDEODRIVER", "kmsdrm");
    }
#endif

#ifdef HAVE_DRM_MASTER_HOOKS
    // Only use the Qt-SDL DRM master interoperability hooks if Qt is using KMS
    g_DisableDrmHooks = QGuiApplication::platformName() != "eglfs";
#endif

#ifdef STEAM_LINK
    // Qt 5.9 from the Steam Link SDK is not able to load any fonts
    // since the Steam Link doesn't include any of the ones it looks
    // for. We know it has NotoSans so we will explicitly ask for that.
    if (app.font().family().isEmpty()) {
        qWarning() << "SL HACK: No default font - using NotoSans";

        QFont fon("NotoSans");
        app.setFont(fon);
    }

    // Move the mouse to the bottom right so it's invisible when using
    // gamepad-only navigation.
    QCursor().setPos(0xFFFF, 0xFFFF);
#elif !SDL_VERSION_ATLEAST(2, 0, 11) && defined(Q_OS_LINUX) && (defined(__arm__) || defined(__aarch64__))
    if (qgetenv("SDL_VIDEO_GL_DRIVER").isEmpty() && QGuiApplication::platformName() == "eglfs") {
        // Look for Raspberry Pi GLES libraries. SDL 2.0.10 and earlier needs some help finding
        // the correct libraries for the KMSDRM backend if not compiled with the RPI backend enabled.
        if (SDL_LoadObject("libbrcmGLESv2.so") != nullptr) {
            qputenv("SDL_VIDEO_GL_DRIVER", "libbrcmGLESv2.so");
        }
        else if (SDL_LoadObject("/opt/vc/lib/libbrcmGLESv2.so") != nullptr) {
            qputenv("SDL_VIDEO_GL_DRIVER", "/opt/vc/lib/libbrcmGLESv2.so");
        }
    }
#endif

#ifndef Q_OS_DARWIN
    // Set the window icon except on macOS where we want to keep the
    // modified macOS 11 style rounded corner icon.
    app.setWindowIcon(QIcon(":/streamlight.ico"));
#endif

    // Sync the Windows Xbox app "My Apps" tile artwork for this exe if the
    // user has added StreamLight to their custom library. No-op when:
    //  - not on Windows
    //  - Xbox app is not installed
    //  - this exe is not in the CustomLibraryManagement manifest
    //  - the tile PNG is already up-to-date
    // See XboxTileArtwork.h for the full mechanism description.
    XboxTileArtwork::applyIfRegistered();

    // Real-time watcher: if the user adds StreamLight to "Le mie app" while
    // this process is already running, react to the manifest change within
    // ~250 ms and re-patch the tile PNG. Singleton parented to qApp; lives
    // for the whole session.
    XboxTileArtwork::instance()->startWatching();

    // This is necessary to show our icon correctly on Wayland
    app.setDesktopFileName("com.moonlight_stream.Moonlight");
    qputenv("SDL_VIDEO_WAYLAND_WMCLASS", "com.moonlight_stream.Moonlight");
    qputenv("SDL_VIDEO_X11_WMCLASS", "com.moonlight_stream.Moonlight");

    // Register our C++ types for QML
    qmlRegisterType<ComputerModel>("ComputerModel", 1, 0, "ComputerModel");
    qmlRegisterType<AppModel>("AppModel", 1, 0, "AppModel");
    qmlRegisterUncreatableType<Session>("Session", 1, 0, "Session", "Session cannot be created from QML");
    qmlRegisterUncreatableType<LaunchCurtain>("LaunchCurtain", 1, 0, "LaunchCurtain",
                                              "LaunchCurtain is owned by the Session");
    qmlRegisterSingletonType<ComputerManager>("ComputerManager", 1, 0,
                                              "ComputerManager",
                                              [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                  return new ComputerManager(StreamingPreferences::get(qmlEngine));
                                              });
    qmlRegisterSingletonType<SystemProperties>("SystemProperties", 1, 0,
                                               "SystemProperties",
                                               [](QQmlEngine*, QJSEngine*) -> QObject* {
                                                   return new SystemProperties();
                                               });
    qmlRegisterSingletonType<AppUpdate>("AppUpdate", 1, 0,
                                        "AppUpdate",
                                        [](QQmlEngine*, QJSEngine*) -> QObject* {
                                            return new AppUpdate();
                                        });
    qmlRegisterSingletonType<SdlGamepadKeyNavigation>("SdlGamepadKeyNavigation", 1, 0,
                                                      "SdlGamepadKeyNavigation",
                                                      [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                          return new SdlGamepadKeyNavigation(StreamingPreferences::get(qmlEngine));
                                                      });
    qmlRegisterSingletonType<StreamingPreferences>("StreamingPreferences", 1, 0,
                                                   "StreamingPreferences",
                                                   [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                       return StreamingPreferences::get(qmlEngine);
                                                   });
    qmlRegisterSingletonType<ShortcutManager>("ShortcutManager", 1, 0,
                                              "ShortcutManager",
                                              [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                  return ShortcutManager::get(qmlEngine);
                                              });
    qmlRegisterSingletonType<Theme>("Theme", 1, 0,
                                    "Theme",
                                    [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                        return Theme::get(qmlEngine);
                                    });
    qmlRegisterSingletonType<InputHints>("InputHints", 1, 0,
                                         "InputHints",
                                         [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                             return InputHints::get(qmlEngine);
                                         });
    qmlRegisterSingletonType<PowerStatus>("PowerStatus", 1, 0,
                                          "PowerStatus",
                                          [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                              return PowerStatus::get(qmlEngine);
                                          });
    qmlRegisterSingletonType<WindowMove>("WindowMove", 1, 0,
                                         "WindowMove",
                                         [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                             return WindowMove::get(qmlEngine);
                                         });
    qmlRegisterSingletonType<WindowChrome>("WindowChrome", 1, 0,
                                           "WindowChrome",
                                           [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                               return WindowChrome::get(qmlEngine);
                                           });
    qmlRegisterSingletonType<UiSound>("UiSound", 1, 0,
                                      "UiSound",
                                      [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                          return UiSound::get(qmlEngine);
                                      });
    qmlRegisterSingletonType<LogsAndCache>("LogsAndCache", 1, 0,
                                           "LogsAndCache",
                                           [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                               return LogsAndCache::get(qmlEngine);
                                           });
    qmlRegisterSingletonType<GameArtStore>("GameArt", 1, 0,
                                           "GameArt",
                                           [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                               return GameArtStore::get(qmlEngine);
                                           });
    qmlRegisterSingletonType<SteamArtwork>("SteamArtwork", 1, 0,
                                           "SteamArtwork",
                                           [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                               return SteamArtwork::get(qmlEngine);
                                           });
    qmlRegisterSingletonType<SignInLaunch>("SignInLaunch", 1, 0,
                                           "SignInLaunch",
                                           [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                               return SignInLaunch::get(qmlEngine);
                                           });
    qmlRegisterSingletonType<TvLink>("TvLink", 1, 0,
                                     "TvLink",
                                     [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                         return TvLink::get(qmlEngine);
                                     });
    qmlRegisterSingletonType<PyroWaveTest>("PyroWaveTest", 1, 0,
                                           "PyroWaveTest",
                                           [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                               return PyroWaveTest::get(qmlEngine);
                                           });

    // Create the identity manager on the main thread
    IdentityManager::get();

    // We require the Material theme
    QQuickStyle::setStyle("Material");

    // Our icons are styled for a dark theme, so we do not allow the user to override this
    qputenv("QT_QUICK_CONTROLS_MATERIAL_THEME", "Dark");

    // Defaults — overridable via env. Match the runtime Material.accent set
    // by main.qml so no dark-green flash before its Component.onCompleted.
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_MATERIAL_ACCENT")) {
        qputenv("QT_QUICK_CONTROLS_MATERIAL_ACCENT", "#00E676");
    }
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_MATERIAL_VARIANT")) {
        qputenv("QT_QUICK_CONTROLS_MATERIAL_VARIANT", "Dense");
    }
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_MATERIAL_PRIMARY")) {
        qputenv("QT_QUICK_CONTROLS_MATERIAL_PRIMARY", "#00E676");
    }

    QQmlApplicationEngine engine;

    // Serves "image://gradient/..." — every large gradient in the app goes through it so the
    // ramps are dithered as they are quantised instead of banding. See backend/gradientimage.h.
    engine.addImageProvider(QLatin1String("gradient"), new DitheredGradientProvider);

    QString initialView;
    bool hasGUI = true;

    switch (commandLineParserResult) {
    case GlobalCommandLineParser::NormalStartRequested:
        // Empty = normal launch (AppShell only). CLI modes set a .qml URL.
        initialView = QString();
        // 8.2.0: started by the sign-in task — the opening animation stops on a choice, and no
        // host is contacted until the user picks StreamLight (backend/signinlaunch.h).
        SignInLaunch::setLaunchedAtSignIn(app.arguments().contains(QString::fromLatin1(SignInLaunch::argument())));
        // 8.4.0: not on Windows' fallback display — the window would freeze when the TV comes up.
        if (app.arguments().contains(QString::fromLatin1(SignInLaunch::argument())))
            SignInLaunch::waitForDisplay();
        // 9.0.0, phase 7, development: STREAMLIGHT_CURTAIN_PREVIEW=launch|slow|quit|pin[;<game>[;<picture>]]
        // opens the launch / quit curtain or the PIN pad on their own, with no stream (gui/CurtainPreview.qml).
        if (qEnvironmentVariableIsSet("STREAMLIGHT_CURTAIN_PREVIEW")) {
            initialView = "qrc:/gui/CurtainPreview.qml";
            engine.rootContext()->setContextProperty("curtainPreview", qEnvironmentVariable("STREAMLIGHT_CURTAIN_PREVIEW"));
        }
        break;
    case GlobalCommandLineParser::StreamRequested:
        {
            initialView = "qrc:/gui/CliStartStreamSegue.qml";
            StreamingPreferences* preferences = StreamingPreferences::get();
            StreamCommandLineParser streamParser;
            // Validated against a throwaway copy, never the global object. The options
            // are applied for real by the launcher, on top of the host's active profile and the
            // game's own settings, exactly as a launch from the GUI builds them — before, they
            // went into the global object and the profile and per-game overrides were never read.
            // It also keeps them out of anything that saves the global object mid-stream.
            StreamingPreferences* validated = preferences->clone(nullptr);
            streamParser.parse(app.arguments(), validated);
            delete validated;
            QString host    = streamParser.getHost();
            QString appName = streamParser.getAppName();
            auto launcher   = new CliStartStream::Launcher(
                host, appName, preferences,
                [streamParser](StreamingPreferences* p) { streamParser.applyTo(p); }, &app);
            engine.rootContext()->setContextProperty("launcher", launcher);
            break;
        }
    case GlobalCommandLineParser::QuitRequested:
        {
            initialView = "qrc:/gui/CliQuitStreamSegue.qml";
            QuitCommandLineParser quitParser;
            quitParser.parse(app.arguments());
            auto launcher = new CliQuitStream::Launcher(quitParser.getHost(), &app);
            engine.rootContext()->setContextProperty("launcher", launcher);
            break;
        }
    case GlobalCommandLineParser::PairRequested:
        {
            initialView = "qrc:/gui/CliPair.qml";
            PairCommandLineParser pairParser;
            pairParser.parse(app.arguments());
            auto launcher = new CliPair::Launcher(pairParser.getHost(), pairParser.getPredefinedPin(), &app);
            engine.rootContext()->setContextProperty("launcher", launcher);
            break;
        }
    case GlobalCommandLineParser::ListRequested:
        {
            ListCommandLineParser listParser;
            listParser.parse(app.arguments());
            auto launcher = new CliListApps::Launcher(listParser.getHost(), listParser, &app);
            launcher->execute(new ComputerManager(StreamingPreferences::get()));
            hasGUI = false;
            break;
        }
    }

    if (hasGUI) {
        engine.rootContext()->setContextProperty("initialView", initialView);
        engine.rootContext()->setContextProperty("runConfigChecks", commandLineParserResult == GlobalCommandLineParser::NormalStartRequested);

        // Load the main.qml file
        engine.load(QUrl(QStringLiteral("qrc:/gui/main.qml")));
        if (engine.rootObjects().isEmpty())
            return -1;

        // 9.0.0, development: STREAMLIGHT_GRAB=<file.png> saves a true-colour picture of the
        // window (backend/devgrab.h).
        DevGrab::grabIfAsked(qobject_cast<QQuickWindow*>(engine.rootObjects().first()));

        // 8.5.0: a screen that comes, goes or replaces the window's — see refitWindowToScreen().
        // Once things have settled: Windows moves the window and changes modes for a moment.
        for (QObject* obj : engine.rootObjects()) {
            QWindow* win = qobject_cast<QWindow*>(obj);
            if (win == nullptr) {
                continue;
            }
            auto* refit = new QTimer(win);
            refit->setSingleShot(true);
            refit->setInterval(700);
            QObject::connect(refit, &QTimer::timeout, win, [win]() { refitWindowToScreen(win); });
            QObject::connect(win, &QWindow::screenChanged, refit, [refit](QScreen*) { refit->start(); });
            QObject::connect(&app, &QGuiApplication::screenAdded, refit, [refit](QScreen*) { refit->start(); });
            QObject::connect(&app, &QGuiApplication::screenRemoved, refit, [refit](QScreen*) { refit->start(); });
            QObject::connect(&app, &QGuiApplication::primaryScreenChanged, refit, [refit](QScreen*) { refit->start(); });
        }

        // Bring our window to the foreground when a second instance asks.
        if (singleInstance != nullptr) {
            QObject::connect(singleInstance, &SingleInstance::raiseRequested, &app, [&engine]() {
                for (QObject* obj : engine.rootObjects()) {
                    QWindow* win = qobject_cast<QWindow*>(obj);
                    if (win == nullptr) {
                        continue;
                    }
                    if (win->visibility() == QWindow::Minimized) {
                        win->showNormal();
                    }
                    win->raise();
                    win->requestActivate();
                }
            });
        }
    }

    int err = app.exec();
    // S54 (10/12/2026): Qt 6.12 crashed tearing the window down at nearly every exit, in two
    // ways — an item that still had the focus reached the window's delivery agent after it was
    // gone (Qt6Quick, QQuickDeliveryAgentPrivate::clearFocusInScope), and an Overlay.* attachment
    // reached the Overlay after it was gone (Qt6Core, QMetaObject::disconnect — the crash of
    // the SER9 on 04/12). Both are about the order ~QQuickWindow destroys things in, so the
    // pages go first, while the window and its Overlay are whole: the focus taken from every
    // item, then the pages the StackView holds destroyed. Measured: a dump at every exit
    // before, none in eight starts and exits after (docs/piano-revisione-ui-in-serie.md, S54).
    for (QObject* root : engine.rootObjects()) {
        auto* window = qobject_cast<QQuickWindow*>(root);
        if (window == nullptr) {
            continue;
        }
        const QList<QQuickItem*> items = window->findChildren<QQuickItem*>()
                                       + window->contentItem()->findChildren<QQuickItem*>();
        for (QQuickItem* item : items) {
            if (item->hasFocus()) {
                item->setFocus(false);
            }
        }
        if (QQuickItem* pages = window->findChild<QQuickItem*>(QStringLiteral("pageStack"))) {
            for (QQuickItem* page : pages->childItems()) {
                if (page->parent() == pages) {
                    delete page;
                }
            }
        }
    }

    // Give worker tasks time to properly exit. Fixes PendingQuitTask
    // sometimes freezing and blocking process exit.
    QThreadPool::globalInstance()->waitForDone(30000);

    // Restore the default logger for all libraries before shutting down ours
#if SDL_VERSION_ATLEAST(3, 0, 0)
    SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
#else
    SDL_LogSetOutputFunction(oldSdlLogFn, oldSdlLogUserdata);
#endif
    qInstallMessageHandler(nullptr);
#ifdef HAVE_FFMPEG
    av_log_set_callback(av_log_default_callback);
#endif

    // We should not be in async logging mode anymore
    Q_ASSERT(g_AsyncLoggingEnabled == 0);

    // Wait for pending log messages to be printed
    s_LoggerThread.waitForDone();

#ifdef Q_OS_WIN32
    // Without an explicit flush, console redirection for the list command
    // doesn't work reliably (sometimes the target file contains no text).
    fflush(stderr);
    fflush(stdout);
#endif

    return err;
}
