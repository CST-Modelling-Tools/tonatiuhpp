#pragma once

// Compiled only with the native benchmark. No per-frame hooks in ordinary
// GUI builds; this also leaves the ordinary benchmark action unchanged.
#ifdef TONATIUHPP_GUI_BENCHMARK
#include <Inventor/actions/SoBoxHighlightRenderAction.h>
#include <QElapsedTimer>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QString>

namespace TonatiuhGraphicsDiagnostics
{
struct Sample
{
    bool synchronize = false;
    bool valid = true;
    unsigned calls = 0;
    qint64 actionNs = 0;
    qint64 preWaitNs = 0;
    qint64 postWaitNs = 0;
    QString vendor, renderer, version;
};

inline thread_local Sample* active = nullptr;

class Capture final
{
public:
    explicit Capture(Sample& sample) : previous(active) { active = &sample; }
    ~Capture() { active = previous; }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;
private:
    Sample* previous;
};

class RenderAction final : public SoBoxHighlightRenderAction
{
public:
    explicit RenderAction(const SbViewportRegion& region)
        : SoBoxHighlightRenderAction(region) {}
    using SoBoxHighlightRenderAction::apply;

    void apply(SoNode* node) override
    {
        Sample* sample = active;
        if (!sample || inApply) {
            SoBoxHighlightRenderAction::apply(node);
            return;
        }
        inApply = true;
        ++sample->calls;
        QOpenGLContext* ctx = QOpenGLContext::currentContext();
        if (!ctx) {
            sample->valid = false;
            SoBoxHighlightRenderAction::apply(node);
            inApply = false;
            return;
        }

        QOpenGLFunctions* gl = ctx->functions();
        if (sample->vendor.isEmpty()) {
            sample->vendor = glString(gl, GL_VENDOR);
            sample->renderer = glString(gl, GL_RENDERER);
            sample->version = glString(gl, GL_VERSION);
            if (sample->vendor.isEmpty() || sample->renderer.isEmpty() ||
                sample->version.isEmpty()) sample->valid = false;
        }
        QElapsedTimer timer;
        if (sample->synchronize) {
            timer.start();
            gl->glFinish();
            sample->preWaitNs += timer.nsecsElapsed();
        }
        timer.start();
        SoBoxHighlightRenderAction::apply(node);
        sample->actionNs += timer.nsecsElapsed();

        // The GL action runs inside the active viewer context. This drains
        // outstanding commands, not the entire GPU time of the frame.
        if (QOpenGLContext::currentContext() != ctx) {
            sample->valid = false;
        } else if (sample->synchronize) {
            timer.start();
            gl->glFinish();
            sample->postWaitNs += timer.nsecsElapsed();
        }
        inApply = false;
    }

private:
    static QString glString(QOpenGLFunctions* gl, GLenum name)
    {
        const GLubyte* value = gl->glGetString(name);
        return value ? QString::fromLatin1(reinterpret_cast<const char*>(value)) : QString();
    }

    bool inApply = false;
};
}
#endif
