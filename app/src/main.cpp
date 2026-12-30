#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QDateTime>
#include <QFileInfo>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>
#include <clocale>
#include <cstdio>
#include <memory>
#include <mpv/client.h>
#include <QtQml/qqmlextensionplugin.h>
#include <algorithm>
#include <cstring>
#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <future>
#endif
#include "MediaFiles.h"
#include "MpvItem.h"
#include "Services.h"
#include "SetupLock.h"
#include "SingleInstance.h"

Q_IMPORT_QML_PLUGIN(EchoPlayPlugin) // the player's QML module is a static library (app/CMakeLists.txt)

// --smoke: libmpv loads and initializes, no window. Used by ctest.
static int smoke()
{
    mpv_handle *mpv = mpv_create();
    if (!mpv) return 1;
    mpv_set_option_string(mpv, "vo", "null");
    if (mpv_initialize(mpv) < 0) return 2;
    char *version = mpv_get_property_string(mpv, "mpv-version");
    std::printf("%s (client API %lu.%lu)\n", version ? version : "?", mpv_client_api_version() >> 16,
                mpv_client_api_version() & 0xffff);
    mpv_free(version);
    mpv_terminate_destroy(mpv);
    return 0;
}

#ifdef Q_OS_WIN
// Loading the graphics driver takes ~160 ms, and Qt starts it only once the window exists. A device made on another
// thread meanwhile does that part early; it is let go once Qt has its own (the window's first frame).
struct EarlyGraphicsDriver
{
    std::future<ID3D11Device *> device = std::async(std::launch::async, [] {
        ID3D11Device *made = nullptr;
        D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                          D3D11_SDK_VERSION, &made, nullptr, nullptr);
        return made;
    });
    void release()
    {
        if (!device.valid()) return;
        if (ID3D11Device *made = device.get()) made->Release();
    }
    ~EarlyGraphicsDriver() { release(); }
};

// Before its first window Qt asks Direct3D 9 which graphics card there is, for an OpenGL bug on some AMD laptops
// (QTBUG-50371). That loads every card's old Direct3D 9 driver, ~150 ms (2026-12-24), and has no switch. EchoPlay does not
// use OpenGL on Windows: Qt's platform plugin gets "no Direct3D 9" for an answer, which it handles. Only that plugin's
// import, in this process; when it is not found, nothing changes.
void skipDirect3D9Check()
{
    auto *base = reinterpret_cast<BYTE *>(GetModuleHandleW(L"qwindows.dll"));
    if (!base) return;
    const auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!imports) return;
    for (auto *dll = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + imports); dll->Name; ++dll) {
        if (_stricmp(reinterpret_cast<const char *>(base + dll->Name), "d3d9.dll") != 0 || !dll->OriginalFirstThunk) continue;
        const auto *name = reinterpret_cast<IMAGE_THUNK_DATA *>(base + dll->OriginalFirstThunk);
        auto *address = reinterpret_cast<IMAGE_THUNK_DATA *>(base + dll->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++address) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            const auto *import = reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + name->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char *>(import->Name), "Direct3DCreate9") != 0) continue;
            void *(WINAPI *none)(UINT) = [](UINT) WINAPI -> void * { return nullptr; };
            DWORD before;
            if (!VirtualProtect(&address->u1.Function, sizeof(address->u1.Function), PAGE_READWRITE, &before)) return;
            address->u1.Function = reinterpret_cast<ULONGLONG>(none);
            VirtualProtect(&address->u1.Function, sizeof(address->u1.Function), before, &before);
            return;
        }
    }
}
#endif

// Started last of all, when everything has saved its state and let go of mpv: an update installed on close.
struct SetupOnClose
{
    QString path;
    ~SetupOnClose()
    {
        if (!path.isEmpty()) SetupLock::startSetup(path, false);
    }
};

int main(int argc, char *argv[])
{
    // --after-setup: the setup starting EchoPlay when the files are in place but its lock is still there, or a launch
    // coming back from comeBackLater.
    const bool afterSetup = std::any_of(argv + 1, argv + argc, [](const char *a) { return !strcmp(a, "--after-setup"); });
    if (!afterSetup && SetupLock::isHeld() && SetupLock::comeBackLater()) return 0;

    SetupOnClose setupOnClose;
    const qint64 tMain = MpvItem::processAgeMsNow();
    // MpvItem renders through libmpv's D3D11 render API on Qt's device. OpenGL was ~750 ms slower to start:
    // the NVIDIA OpenGL driver init alone took that long before the first frame (measured 2026-10-31).
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#else
    // libmpv's render API has no Vulkan or Metal path: Linux and macOS render through OpenGL.
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#ifdef Q_OS_MACOS
    QSurfaceFormat format = QSurfaceFormat::defaultFormat(); // macOS gives a 2.1 context unless asked for core
    format.setVersion(4, 1);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);
#endif
#endif
    QGuiApplication app(argc, argv);
#ifdef Q_OS_WIN
    skipDirect3D9Check();
#endif
    const qint64 tApp = MpvItem::processAgeMsNow();
    QCoreApplication::setApplicationName("EchoPlay"); // config folder: %LOCALAPPDATA%/EchoPlay on Windows
    std::setlocale(LC_NUMERIC, "C"); // libmpv requires it

    QCommandLineParser cli;
    cli.addPositionalArgument("file", "Video to play.");
    QCommandLineOption bench("bench", "Log a BENCH line after <seconds>, then quit.", "seconds", "0");
    QCommandLineOption noGlass("no-glass", "Hide the glass panels.");
    QCommandLineOption mix("mix", "Mix audio tracks 1 and 2 through lavfi-complex.");
    QCommandLineOption logFile("log-file", "mpv log file.", "path");
    QCommandLineOption smokeOpt("smoke", "Initialize libmpv without a window and exit.");
    QCommandLineOption mixToggle("mix-toggle", "Switch between the mix and track 1 alone every 2 s while playing.");
    QCommandLineOption shotAt("shot-at", "Pause at <seconds>, save a window screenshot to --shot-out, quit.", "seconds", "-1");
    QCommandLineOption shotOut("shot-out", "Screenshot path for --shot-at.", "path");
    QCommandLineOption thumbScrub("thumb-scrub", "Request a seek-bar preview every 50 ms while playing, like a pointer on the seek bar.");
    QCommandLineOption tierCycle("tier-cycle", "Switch the picture tier every 2 s while playing (Ultra, Low, Normal, ...).");
    QCommandLineOption afterSetupOpt("after-setup", "The setup's lock does not apply (installer/windows/v2/EchoPlay.iss, SetupLock.cpp).");
    QCommandLineOption startIn("start-in", "Measure a real start (tools/startup.sh): settings in <folder>, no hand-over, no update check, quits once the bar can be used.", "folder");
    cli.addOptions({startIn, bench, noGlass, mix, logFile, smokeOpt, mixToggle, shotAt, shotOut, thumbScrub, tierCycle, afterSetupOpt});
    cli.addHelpOption();
    cli.process(app);
    if (cli.isSet(smokeOpt)) return smoke();
    // Absolute: a running instance resolves paths against its own working folder, and resume positions are
    // keyed by path. URLs pass unchanged.
    const QString arg = cli.positionalArguments().value(0);
    const QString asked = QFileInfo::exists(arg) ? QFileInfo(arg).absoluteFilePath() : arg;
    const QString file = MediaFiles::opens(asked) ? asked : QString();

    // One window per user: a second launch hands its file to the running one and exits. Bench and shot runs
    // stay independent (tools/bench.sh starts many in a row).
    std::unique_ptr<SingleInstance> instance;
    const bool alone = cli.isSet(bench) || cli.isSet(startIn) || cli.value(shotAt).toDouble() >= 0;
    if (!alone) {
        instance = std::make_unique<SingleInstance>(SingleInstance::defaultName());
        const qint64 age = MpvItem::processAgeMsNow(); // the hand-over time counts from this process's creation
        const qint64 created = QDateTime::currentMSecsSinceEpoch() - (age < 0 ? 0 : age);
        if (instance->sendToRunning(asked, created)) return 0;
        instance->listen();
    }

#ifdef Q_OS_WIN
    EarlyGraphicsDriver graphics; // after the hand-over above: a second launch opens no window
#endif

    // Declared before the engine so it outlives it. QML reaches it through the singletons' create().
#ifdef Q_OS_MACOS
    const QString dataDir = QCoreApplication::applicationDirPath() + "/../Resources"; // EchoPlay.app/Contents/Resources
#else
    const QString dataDir = QCoreApplication::applicationDirPath();
#endif
    Services services(cli.isSet(startIn) ? cli.value(startIn) : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation), dataDir, ECHOPLAY_VERSION);
    // 4 s after launch, so the TLS start-up never competes with the first frame. Bench and shot runs stay
    // offline (comparable measurements).
    if (!alone)
        QTimer::singleShot(4000, &services.updates, [&services] {
            services.updater.removeOldSetups();
            services.updates.start();
        });

    QQmlApplicationEngine engine;
    const qint64 tEngine = MpvItem::processAgeMsNow();
    engine.setInitialProperties({
        {"file", file},
        {"benchSeconds", cli.value(bench).toInt()},
        {"glass", !cli.isSet(noGlass)},
        {"mix", cli.isSet(mix)},
        {"logFile", cli.value(logFile)},
        {"mixToggle", cli.isSet(mixToggle)},
        {"thumbScrub", cli.isSet(thumbScrub)},
        {"tierCycle", cli.isSet(tierCycle)},
        {"shotAt", cli.value(shotAt).toDouble()},
        {"shotOut", cli.value(shotOut)},
        {"startup", QVariantMap{{"main_ms", tMain}, {"app_ms", tApp}, {"engine_ms", tEngine}, {"quit", cli.isSet(startIn)}}},
        {"instance", QVariant::fromValue<QObject *>(instance.get())},
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("EchoPlay", "Main");
    if (file != asked && !engine.rootObjects().isEmpty()) // it says why, on the start screen
        QMetaObject::invokeMethod(engine.rootObjects().first(), "openPath", Q_ARG(QVariant, asked));
#ifdef Q_OS_WIN
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0)))
        QObject::connect(window, &QQuickWindow::frameSwapped, &app, [&graphics] { graphics.release(); }, Qt::SingleShotConnection);
#endif
    const int code = app.exec();
    // Closing takes a moment. A clip opened during it goes nowhere near this process: it comes back after the setup, or
    // with none waiting it starts on its own. The lock first, or it could slip between the two.
    setupOnClose.path = services.updater.setupOnClose();
    if (!setupOnClose.path.isEmpty()) SetupLock::hold();
    if (instance) instance->stopListening();
    return code;
}
