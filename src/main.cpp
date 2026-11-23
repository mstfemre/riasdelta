// riasdelta — battery, sound, EQ and microphone settings for the ASUS ROG Delta S Wireless.

#include <QGuiApplication>
#include <QDir>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QtQml>

#include "alerts.h"
#include "audio.h"
#include "battery.h"
#include "processing.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("riasdelta");
    app.setApplicationDisplayName("RiasDelta");
    app.setApplicationVersion(APP_VERSION);
    const QStringList args = app.arguments();

    // One instance: it lives in the background (autostarted with --hide) to
    // watch the battery, and launching the app again only brings its window
    // back. `riasdelta --quit` ends it. A --screenshot run stands alone.
    const bool screenshot = args.contains("--screenshot");
    if (!screenshot) {
        QLocalSocket running;
        running.connectToServer("riasdelta");
        if (running.waitForConnected(300)) {
            running.write(args.contains("--quit") ? "quit" : args.contains("--hide") ? "" : "show");
            running.flush();
            running.waitForBytesWritten(300);
            return 0;
        }
        if (args.contains("--quit"))
            return 0;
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
    Alerts alerts(&battery, &audio);

    // The receiver's HID node appears a moment after its sound card; look for
    // it again once PipeWire has seen the dongle come or go.
    QObject::connect(&audio, &Audio::presenceChanged, &battery, [&battery] {
        QTimer::singleShot(800, &battery, &Battery::rescan);
    });

    qmlRegisterUncreatableType<Battery>("RiasDelta", 1, 0, "Battery", "Battery is provided by the app");

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("audio", &audio);
    engine.rootContext()->setContextProperty("battery", &battery);
    engine.rootContext()->setContextProperty("processing", &processing);
    engine.rootContext()->setContextProperty("alerts", &alerts);
    engine.rootContext()->setContextProperty("startHidden", args.contains("--hide"));
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `riasdelta --screenshot out.png [height]`: render the whole window once
    // it has settled and save it (README images and visual checks; pair it
    // with QT_QPA_PLATFORM=offscreen).
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QLocalServer server;
    if (!screenshot) {
        QLocalServer::removeServer("riasdelta");  // a socket left by a crash
        server.listen("riasdelta");
    }
    QObject::connect(&server, &QLocalServer::newConnection, &app, [&server, window] {
        QLocalSocket *client = server.nextPendingConnection();
        QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        QObject::connect(client, &QLocalSocket::readyRead, client, [client, window] {
            const QByteArray message = client->readAll();
            if (message == "quit") {
                QCoreApplication::quit();
            } else if (message == "show") {
                window->show();
                window->raise();
                window->requestActivate();
            }
        });
    });

    if (const int at = args.indexOf("--screenshot"); at > 0 && at + 1 < args.size()) {
        window->show();
        if (at + 2 < args.size())
            window->setHeight(args[at + 2].toInt());
        const QString path = args[at + 1];
        QTimer::singleShot(2500, window, [window, path] {
            window->grabWindow().save(path);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
