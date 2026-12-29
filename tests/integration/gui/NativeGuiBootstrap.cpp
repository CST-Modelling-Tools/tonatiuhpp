// Linked only by the independent GUI acceptance host, never by the installed app.
#include <QApplication>
#include <QCoreApplication>
#include <QSettings>
#include <QTimer>
#include "NativeGuiAcceptance.h"
#include "main/MainWindow.h"

namespace {
void attachToVisibleMainWindow()
{
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* window = qobject_cast<MainWindow*>(widget);
        if (window && window->isVisible()) {
            installNativeGuiAcceptance(window);
            return;
        }
    }
    // Splash screens may dispatch events before the real window exists.
    QTimer::singleShot(50, QCoreApplication::instance(), attachToVisibleMainWindow);
}

void configureAcceptance()
{
    if (qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_REPORT").isEmpty())
        return;
    const QString settings = qEnvironmentVariable("TONATIUHPP_NATIVE_GUI_SETTINGS_DIR");
    if (settings.isEmpty())
        qFatal("Native GUI acceptance needs a disposable settings directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings);
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings);
    QTimer::singleShot(0, QCoreApplication::instance(), attachToVisibleMainWindow);
}
}
Q_COREAPP_STARTUP_FUNCTION(configureAcceptance)
