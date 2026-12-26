#include <QQuick3DInstancing>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <QCoreApplication>
#include <QList>
#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>
#include <QColor>
#include <QDebug>
#include <QFileInfo>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <QVariant>

class FieldInstances : public QQuick3DInstancing
{
    Q_OBJECT
    Q_PROPERTY(int count READ count CONSTANT)
    Q_PROPERTY(int columns READ columns CONSTANT)
    Q_PROPERTY(double span READ span CONSTANT)
public:
    explicit FieldInstances(int n)
        : n_(n), columns_(int(std::ceil(std::sqrt(double(n))))),
          rows_((n + columns_ - 1) / columns_)
    {
        data_.reserve(qsizetype(n_) * sizeof(InstanceTableEntry));
        for (int i = 0; i < n_; ++i) {
            // Tonatiuh (x,y,z) -> Qt (x,z,-y), preserving handedness.
            // #Rectangle lies in local XY, with sides of 100 units.
            const auto entry = calculateTableEntry(center(i), {0.06f, 0.0428f, 1.f},
                {-90.f + tilt(i), 0.f, 0.f}, QColor(Qt::white));
            data_.append(reinterpret_cast<const char *>(&entry), sizeof(entry));
        }
    }

    int count() const { return n_; }
    int columns() const { return columns_; }
    double span() const { return 8.0 * std::max(columns_, rows_); }
    qsizetype bytes() const { return data_.size(); }
    float tilt(int i) const { return 10.f + 5.f * (i % 5); }
    Q_INVOKABLE QVector3D center(int i) const
    {
        if (i < 0 || i >= n_) return {};
        return {8.f * (i % columns_ - (columns_ - 1) * 0.5f), 2.f,
                -8.f * (i / columns_ - (rows_ - 1) * 0.5f)};
    }

    bool check()
    {
        int count = 0;
        // Check the actual buffer, not only the requested count.
        const QByteArray buffer = getInstanceBuffer(&count);
        if (count != n_ || buffer.size() != qsizetype(n_) * sizeof(InstanceTableEntry))
            return false;
        for (int i = 0; i < n_; ++i) {
            InstanceTableEntry entry;
            std::memcpy(&entry, buffer.constData() + qsizetype(i) * sizeof(entry), sizeof(entry));
            const QVector3D p = center(i);
            const float radians = (-90.f + tilt(i)) * 0.017453292519943295f;
            const float c = std::cos(radians), s = std::sin(radians);
            const QVector4D expected[] = {
                {0.06f, 0.f, 0.f, p.x()},
                {0.f, 0.0428f * c, -s, p.y()},
                {0.f, 0.0428f * s, c, p.z()}
            };
            if ((entry.row0 - expected[0]).length() > 0.001f ||
                (entry.row1 - expected[1]).length() > 0.001f ||
                (entry.row2 - expected[2]).length() > 0.001f)
                return false;
        }
        return true;
    }

protected:
    QByteArray getInstanceBuffer(int *instanceCount) override
    {
        if (instanceCount) *instanceCount = n_;
        return data_; // Immutable, implicitly shared. No per-frame rebuild.
    }

private:
    int n_, columns_, rows_;
    QByteArray data_;
};

class Benchmark : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running CONSTANT)
    Q_PROPERTY(bool shadows READ shadows CONSTANT)
    Q_PROPERTY(double angle READ angle NOTIFY angleChanged)
public:
    Benchmark(FieldInstances &field, bool shadows, int frames, int warmup,
              QString output, double constructionMs)
        : field_(field), shadows_(shadows), frames_(frames), warmup_(warmup),
          output_(output), constructionMs_(constructionMs) {}
    bool running() const { return !output_.isEmpty(); }
    bool shadows() const { return shadows_; }
    double angle() const { return angle_; }

    void attach(QQuickWindow *window)
    {
        window_ = window;
        if (!running()) return;
        samples_.reserve(frames_);
        connect(window_, &QQuickWindow::frameSwapped, this, &Benchmark::onSwap,
                Qt::QueuedConnection);
        QTimer::singleShot(600000, this, &Benchmark::timeout);
        startup_.start();
    }

signals:
    void angleChanged();

private slots:
    void onSwap()
    {
        if (done_ || !window_->isExposed()) return;
        if (!clock_.isValid()) {
            firstFrameMs_ = startup_.nsecsElapsed() / 1e6;
            clock_.start();
        } else {
            const qint64 elapsed = clock_.nsecsElapsed();
            clock_.restart();
            ++intervals_;
            if (intervals_ == warmup_) {
                // Pick after warm-up, before timing. Exclude the probe itself.
                QVariant returned;
                const bool invoked = QMetaObject::invokeMethod(window_, "verifyPick",
                    Q_RETURN_ARG(QVariant, returned));
                pickVerified_ = invoked && returned.toBool();
                clock_.restart();
            } else if (intervals_ > warmup_) {
                samples_.append(elapsed);
            }
            if (samples_.size() == frames_) {
                finish();
                return;
            }
        }
        angle_ = 0.15 * (intervals_ + 1);
        emit angleChanged();
        window_->update();
    }
    void timeout()
    {
        if (!done_) {
            qCritical() << "Timed out waiting for visible frame swaps";
            QCoreApplication::exit(2);
        }
    }

private:
    void finish()
    {
        done_ = true;
        const auto api = QQuickWindow::graphicsApi();
        QString backend;
        switch (api) {
        case QSGRendererInterface::OpenGL: backend = "opengl"; break;
        case QSGRendererInterface::Direct3D11: backend = "d3d11"; break;
        case QSGRendererInterface::Vulkan: backend = "vulkan"; break;
        case QSGRendererInterface::Metal: backend = "metal"; break;
        default: backend = QString("unsupported-%1").arg(int(api)); break;
        }
        QJsonArray times;
        for (qint64 value : samples_) times.append(double(value));
        const bool passed = pickVerified_ && !backend.startsWith("unsupported");
        const QJsonObject report{
            {"schema", "tonatiuhpp.quick3d-prototype.v1"},
            {"status", passed ? "PASS" : "FAIL"},
            {"mirror_count", field_.count()}, {"shadows_requested", shadows_},
            {"backend", backend}, {"qt_version", qVersion()},
            {"instance_bytes", double(field_.bytes())},
            {"table_construction_ms", constructionMs_},
            {"first_swap_ms", firstFrameMs_},
            {"pick_verified", pickVerified_},
            {"width_px", qRound(window_->width() * window_->devicePixelRatio())},
            {"height_px", qRound(window_->height() * window_->devicePixelRatio())},
            {"warmup_intervals", warmup_}, {"frame_ns", times},
            {"measurement", "GUI delivery interval between frameSwapped notifications; includes presentation pacing"}
        };
        QSaveFile file(output_);
        const QByteArray encoded = QJsonDocument(report).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(encoded) != encoded.size() || !file.commit()) {
            qCritical() << "Cannot write report:" << output_ << file.errorString();
            QCoreApplication::exit(2);
            return;
        }
        QCoreApplication::exit(passed ? 0 : 1);
    }

    FieldInstances &field_;
    bool shadows_, done_ = false, pickVerified_ = false;
    int frames_, warmup_, intervals_ = 0;
    QString output_;
    double constructionMs_, firstFrameMs_ = 0, angle_ = 0;
    QQuickWindow *window_ = nullptr;
    QElapsedTimer startup_, clock_;
    QList<qint64> samples_;
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription("Isolated, synthetic Qt Quick 3D heliostat visualization prototype");
    parser.addHelpOption();
    parser.addOptions({
        QCommandLineOption(QStringLiteral("count"), "Number of heliostats (1-1000000).", "N", "10000"),
        QCommandLineOption(QStringLiteral("shadows"), "Request visual shadows: on or off.", "mode", "off"),
        QCommandLineOption(QStringLiteral("frames"), "Number of measured swap intervals.", "N", "60"),
        QCommandLineOption(QStringLiteral("warmup"), "Number of discarded swap intervals (at least 5).", "N", "30"),
        QCommandLineOption(QStringLiteral("output"), "Write JSON report and exit; otherwise interactive.", "file"),
        QCommandLineOption(QStringLiteral("self-test"), "Verify deterministic instance buffers and exit.")
    });
    parser.process(app);
    bool countOk, framesOk, warmupOk;
    const int count = parser.value("count").toInt(&countOk);
    const int frames = parser.value("frames").toInt(&framesOk);
    const int warmup = parser.value("warmup").toInt(&warmupOk);
    const QString shadows = parser.value("shadows");
    if (!countOk || count < 1 || count > 1000000 ||
        !framesOk || frames < 1 || frames > 10000 ||
        !warmupOk || warmup < 5 || warmup > 10000 ||
        (shadows != "on" && shadows != "off")) parser.showHelp(2);
    if (parser.isSet("output") && (parser.value("output").isEmpty() ||
        QFileInfo::exists(parser.value("output")))) {
        qCritical() << "Output must be a new file";
        return 2;
    }
    if (parser.isSet("self-test")) {
        for (int n : {1, 7, 1000, 10000, 70000, 100000}) {
            FieldInstances field(n);
            if (!field.check()) return 1;
            if (field.center(0).y() != 2.f ||
                field.center(n - 1).y() != 2.f) return 1;
        }
        qInfo() << "PASS: instance tables and identities";
        return 0;
    }
    QElapsedTimer timer;
    timer.start();
    FieldInstances field(count);
    const double constructionMs = timer.nsecsElapsed() / 1e6;
    if (!field.check()) return 1;
    Benchmark benchmark(field, shadows == "on", frames, warmup, parser.value("output"), constructionMs);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("fieldInstances", &field);
    engine.rootContext()->setContextProperty("benchmark", &benchmark);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().size() != 1) return 2;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!window) return 2;
    benchmark.attach(window);
    window->show();
    return app.exec();
}

#include "main.moc"
