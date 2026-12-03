// riasdelta — battery, sound, EQ and microphone settings for the ASUS ROG Delta S Wireless.

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QtQml>

#include "alerts.h"
#include "audio.h"
#include "battery.h"
#include "processing.h"
#include "session.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("riasdelta");
    app.setApplicationDisplayName("RiasDelta");
    app.setApplicationVersion(APP_VERSION);
    const QStringList args = app.arguments();

    // `--screenshot out.png [height]` renders the window once and exits. It
    // stands alone: no lock, no socket, and nothing live (see Alerts below).
    const int screenshotAt = args.indexOf("--screenshot");
    const bool screenshot = screenshotAt >= 0;
    if (screenshot && screenshotAt + 1 >= args.size()) {
        fputs("usage: riasdelta --screenshot <file.png> [height]\n", stderr);
        return 2;
    }

    // One instance: it lives in the background (autostarted with --hide) to
    // watch the battery, and launching the app again only brings its window
    // back. `riasdelta --quit` ends it; --toggle-mute and --toggle-mic flip
    // the headset's output or microphone mute (for key bindings).
    // The socket and lock are per user, in the runtime directory.
    const QString runtimeDirectory = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString socketPath = runtimeDirectory + "/riasdelta.sock";
    QLockFile lock(runtimeDirectory + "/riasdelta.lock");
    QLocalServer server;
    const bool quitRequested = args.contains("--quit");
    const bool toggleMute = args.contains("--toggle-mute");
    const bool toggleMic = args.contains("--toggle-mic");
    if (!screenshot) {
        const QByteArray command = quitRequested ? "quit" : toggleMute ? "toggle-mute" : toggleMic ? "toggle-mic"
                                 : args.contains("--hide") ? "" : "show";
        QDir().mkpath(runtimeDirectory);
        // Whoever holds the lock is the instance (possibly still starting up):
        // pass the command on, retrying while its socket is not listening yet.
        QElapsedTimer waited;
        waited.start();
        while (!lock.tryLock(0)) {
            QLocalSocket running;
            running.connectToServer(socketPath);
            if (running.waitForConnected(200)) {
                running.write(command);
                running.flush();
                running.waitForBytesWritten(500);
                return 0;
            }
            if (waited.elapsed() > 2000) {
                fputs("riasdelta: another instance holds the lock but does not answer\n", stderr);
                return 1;
            }
            QThread::msleep(100);
        }
        if (quitRequested)
            return 0;
        // Only safe to remove a socket left by a crash while holding the lock.
        QLocalServer::removeServer(socketPath);
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!server.listen(socketPath))
            fprintf(stderr, "riasdelta: cannot listen on %s: %s\n", qPrintable(socketPath), qPrintable(server.errorString()));
    }
    app.setQuitOnLastWindowClosed(false);

    // Matches the window to riasdelta.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("riasdelta");
    app.setWindowIcon(QIcon::fromTheme("riasdelta"));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes. Turkish unless Omarchy
    // has a language picked.
    Translator translator({}, ":/i18n", "tr");
    app.installTranslator(&translator);

    Theme theme;
    Audio audio;
    Battery battery;
    // A screenshot run must not touch the running filters or their files.
    Processing processing(screenshot ? QDir::tempPath() + "/riasdelta-screenshot" : QString(), {}, !screenshot);
    // A screenshot run must not send notifications or move the default sink.
    Alerts alerts(&battery, &audio, {}, !screenshot);
    Session session;

    // The receiver's HID node appears a moment after its sound card; look for
    // it again once PipeWire has seen the dongle come or go.
    QObject::connect(&audio, &Audio::presenceChanged, &battery, [&battery] {
        QTimer::singleShot(800, &battery, &Battery::rescan);
    });

    qmlRegisterUncreatableType<Battery>("RiasDelta", 1, 0, "Battery", "Battery is provided by the app");

    // Commands from later launches. A "show" before the window exists is
    // remembered and handled once it is up.
    bool windowReady = false, pendingShow = false;
    QQuickWindow *shownWindow = nullptr;
    QObject::connect(&server, &QLocalServer::newConnection, &app, [&] {
        QLocalSocket *client = server.nextPendingConnection();
        QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        QObject::connect(client, &QLocalSocket::readyRead, client, [&, client] {
            const QByteArray message = client->readAll();
            if (message == "quit") {
                QCoreApplication::quit();
            } else if (message == "show") {
                if (!windowReady) {
                    pendingShow = true;
                } else {
                    shownWindow->show();
                    shownWindow->raise();
                    shownWindow->requestActivate();
                }
            } else if (message == "toggle-mute") {
                audio.toggleOutputMute();
            } else if (message == "toggle-mic") {
                audio.toggleInputMute();
            }
        });
    });

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("audio", &audio);
    engine.rootContext()->setContextProperty("battery", &battery);
    engine.rootContext()->setContextProperty("processing", &processing);
    engine.rootContext()->setContextProperty("alerts", &alerts);
    engine.rootContext()->setContextProperty("session", &session);
    // A toggle on first start is done without opening the window.
    engine.rootContext()->setContextProperty("startHidden", args.contains("--hide") || toggleMute || toggleMic);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    shownWindow = window;
    auto showWindow = [window] {
        window->show();
        window->raise();
        window->requestActivate();
    };
    // A "show" that arrived while the window was still being built.
    if (pendingShow)
        showWindow();
    pendingShow = false;
    windowReady = true;

    // First start with --toggle-*: do it once Audio has read the sound state.
    if (toggleMute || toggleMic)
        QObject::connect(&audio, &Audio::stateChanged, &audio, [&audio, toggleMute] {
            if (toggleMute) audio.toggleOutputMute(); else audio.toggleInputMute();
        }, Qt::SingleShotConnection);

    // Render the whole window once it has settled and save it (README images
    // and visual checks; pair it with QT_QPA_PLATFORM=offscreen).
    if (screenshot) {
        window->show();
        if (screenshotAt + 2 < args.size())
            window->setHeight(args[screenshotAt + 2].toInt());
        const QString path = args[screenshotAt + 1];
        QTimer::singleShot(2500, window, [window, path] {
            window->grabWindow().save(path);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
