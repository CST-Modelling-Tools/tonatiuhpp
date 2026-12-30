// Tonatiuh++ production command-line entrypoint: QCoreApplication only.
// The GUI owns its own QApplication entrypoint. They share one kernel.
#include <QCoreApplication>
#ifndef TPP_NATIVE_CLI_ONLY
#include "core/TonatiuhCore.h"
#endif
#include "headless/HeadlessCommandRunner.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Tonatiuh++ CLI"));
    app.setApplicationVersion(QString::fromLatin1(APP_VERSION));
#ifndef TPP_NATIVE_CLI_ONLY
    TonatiuhCore::setHeadlessPluginMode(true);
#endif
    HeadlessCommandRunner runner;
    return runner.run(app.arguments());
}
