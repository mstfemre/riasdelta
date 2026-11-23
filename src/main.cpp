// riasdelta — battery, sound, EQ and microphone settings for the ASUS ROG Delta S Wireless.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QtQml>

#include "audio.h"
#include "battery.h"
#include "processing.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("riasdelta");
    app.setApplicationDisplayName("RiasDelta");
    app.setApplicationVersion("0.2.1");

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
    Processing processing;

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
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `riasdelta --screenshot out.png [height]`: render the whole window once
    // it has settled and save it (README images and visual checks; pair it
    // with QT_QPA_PLATFORM=offscreen).
    const QStringList args = app.arguments();
    if (const int at = args.indexOf("--screenshot"); at > 0 && at + 1 < args.size()) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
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
