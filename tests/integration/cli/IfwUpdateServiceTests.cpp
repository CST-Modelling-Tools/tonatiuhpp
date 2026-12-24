#include "IfwUpdateService.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QTextStream>
#include <QStringList>

#include <cstdio>

namespace
{
struct Case {
    const char* name;
    const char* output;
    const char* error;
    int exitCode;
    IfwUpdateService::Status expected;
};

bool runCase(const Case& test)
{
    qputenv("TONATIUHPP_TEST_IFW_STDOUT", test.output);
    qputenv("TONATIUHPP_TEST_IFW_STDERR", test.error);
    qputenv("TONATIUHPP_TEST_IFW_EXIT", QByteArray::number(test.exitCode));

    IfwUpdateService service(QCoreApplication::applicationFilePath());
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&service, &IfwUpdateService::statusChanged, &loop,
        [&loop](IfwUpdateService::Status status) {
            if (status != IfwUpdateService::Checking)
                loop.quit();
        });
    timeout.start(5000);
    service.checkForUpdates();
    if (service.isChecking())
        loop.exec();

    const QString details = service.updateDetails();
    const QString output = QString::fromLatin1(test.output).trimmed();
    const QString error = QString::fromLatin1(test.error).trimmed();
    // Normalize Windows CRT newlines when verifying captured diagnostics.
    QString normalized = details;
    normalized.replace("\r\n", "\n");
    QString expectedOutput = output;
    expectedOutput.replace("\r\n", "\n");
    QString expectedError = error;
    expectedError.replace("\r\n", "\n");
    const bool pass = service.status() == test.expected &&
        normalized.contains(expectedOutput) && normalized.contains(expectedError);
    QTextStream log(pass ? stdout : stderr);
    log << (pass ? "PASS: " : "FAIL: ") << test.name;
    if (!pass)
        log << " expected=" << test.expected << " actual=" << service.status()
            << " details=" << details;
    log << Qt::endl;
    return pass;
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() == 2 && app.arguments().at(1) == "check-updates") {
        // This executable doubles as a controlled MaintenanceTool subprocess.
        const QByteArray output = qgetenv("TONATIUHPP_TEST_IFW_STDOUT");
        const QByteArray error = qgetenv("TONATIUHPP_TEST_IFW_STDERR");
        std::fwrite(output.constData(), 1, output.size(), stdout);
        std::fwrite(error.constData(), 1, error.size(), stderr);
        return qEnvironmentVariableIntValue("TONATIUHPP_TEST_IFW_EXIT");
    }

    using S = IfwUpdateService;
    const char* observed =
        "[0] Arguments: C:/tonatiuhpp_29/MaintenanceTool.exe, check-updates\n"
        "[48] Operations sanity check succeeded.\n"
        "[84] Using metadata cache\n[84] Found 2 cached items.\n"
        "[88] Retrieving information from remote repositories...\n"
        "[369] Loading component scripts...\n[376] Loading component scripts...\n"
        "<?xml version=\"1.0\"?>\n<updates>\n"
        "    <update name=\"Tonatiuh++\" version=\"0.1.8.31\" size=\"135787206\" id=\"com.tonatiuhpp.app\"/>\n"
        "</updates>\n";
    const Case cases[] = {
        {"reported IFW response", observed, "", 0, S::UpdateAvailable},
        {"stderr diagnostics", "<updates><update id=\"app\" version=\"2\"/></updates>",
            "[60] Loading component scripts...\n", 0, S::UpdateAvailable},
        {"multiple updates", "<updates><update id=\"app\" version=\"2\"/><update id=\"tools\" version=\"3\"/></updates>", "", 0, S::UpdateAvailable},
        {"empty XML", "<?xml version=\"1.0\"?>\n<updates/>", "", 0, S::UpToDate},
        {"empty XML with logs", "[9] Checking\n<updates>\n</updates>", "[10] done\n", 0, S::UpToDate},
        {"XML precedes prose interpretation", "No updates available.\n<updates><update id=\"app\" version=\"2\"/></updates>", "", 0, S::UpdateAvailable},
        {"legacy available", "[1] Updates available.", "", 0, S::UpdateAvailable},
        {"legacy no updates", "[4] There are currently no updates available.", "", 0, S::UpToDate},
        {"IFW warning no updates", "[4] Warning: There are currently no updates available.", "", 0, S::UpToDate},
        {"IFW warning with log context", "[4] Warning: There are currently no updates available. (commandlineinterface.cpp:247, int CommandLineInterface::checkUpdates())", "", 0, S::UpToDate},
        {"contradictory prose", "Updates available.\nNo updates available.", "", 0, S::CheckFailed},
        {"truncated XML", "No updates available.\n<updates>", "", 0, S::CheckFailed},
        {"wrong root", "<packages/>", "", 0, S::CheckFailed},
        {"missing attributes", "<updates><update id=\"app\"/></updates>", "", 0, S::CheckFailed},
        {"unexpected nested element", "<updates><update id=\"app\" version=\"2\"><other/></update></updates>", "", 0, S::CheckFailed},
        {"trailing garbage", "<updates/>\ncorrupt", "", 0, S::CheckFailed},
        {"multiple XML documents", "<updates/>\n<updates/>", "", 0, S::CheckFailed},
        {"DTD", "<!DOCTYPE updates><updates/>", "", 0, S::CheckFailed},
        {"unrecognized", "[2] Fetching latest update information...", "", 0, S::CheckFailed},
        {"empty response", "", "", 0, S::CheckFailed},
        {"nonzero response", observed, "", 1, S::CheckFailed},
    };
    bool pass = true;
    for (const Case& test : cases)
        if (!runCase(test))
            pass = false;
    return pass ? 0 : 1;
}
