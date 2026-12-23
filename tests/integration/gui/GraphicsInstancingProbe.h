#pragma once

// Native benchmark only. An isolated GL context, not a second scene renderer.
#ifdef TONATIUHPP_GUI_BENCHMARK
#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QScreen>
#include <QSurfaceFormat>
#include <QVector3D>
#include <cmath>
#include <vector>

namespace TonatiuhInstancingProbe
{
struct Instance
{
    GLfloat x, y, sine, cosine, inverseFocus;
};

inline QString glString(QOpenGLExtraFunctions& gl, GLenum key)
{
    const GLubyte* value = gl.glGetString(key);
    return value ? QString::fromLatin1(reinterpret_cast<const char*>(value)) : QString();
}

inline GLuint compileShader(QOpenGLExtraFunctions& gl, GLenum type, const char* text, QString& error)
{
    const GLuint shader = gl.glCreateShader(type);
    if (!shader) { error = "Cannot allocate shader"; return 0; }
    gl.glShaderSource(shader, 1, &text, nullptr);
    gl.glCompileShader(shader);
    GLint ok = 0;
    gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    GLint size = 0;
    gl.glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &size);
    QByteArray log(size > 0 ? size : 1, '\0');
    gl.glGetShaderInfoLog(shader, log.size(), nullptr, log.data());
    error = QString::fromUtf8(log);
    gl.glDeleteShader(shader);
    return 0;
}

inline QJsonObject measure(QOpenGLExtraFunctions& gl, int count, int frames,
                           int width, int height, bool parabolic)
{
    QJsonObject result{
        {"status", "FAIL"}, {"mirror_count", count}, {"frames", frames},
        {"width_px", width}, {"height_px", height},
        {"surface", parabolic ? "parabolic" : "planar"},
        {"gl_vendor", glString(gl, GL_VENDOR)}, {"gl_renderer", glString(gl, GL_RENDERER)},
        {"gl_version", glString(gl, GL_VERSION)}
    };
    const char* vertexSource = R"GLSL(#version 330 core
layout(location=0) in vec2 localPosition;
layout(location=1) in vec4 pose;
layout(location=2) in float inverseFocus;
uniform mat4 viewProjection;
out vec3 normal;
void main() {
    float x = localPosition.x, y = localPosition.y;
    float z = (x*x+y*y)*inverseFocus*0.25;
    vec3 n = normalize(vec3(-x*inverseFocus,-y*inverseFocus,2.0));
    normal = vec3(n.x, pose.w*n.y-pose.z*n.z, pose.z*n.y+pose.w*n.z);
    vec3 p = vec3(pose.x+x, pose.y+pose.w*y-pose.z*z,
                  2.0+pose.z*y+pose.w*z);
    gl_Position = viewProjection*vec4(p,1.0);
}
)GLSL";
    const char* fragmentSource = R"GLSL(#version 330 core
in vec3 normal;
out vec4 color;
void main() {
    float light = 0.35+0.65*max(dot(normalize(normal),normalize(vec3(0.3,0.5,1.0))),0.0);
    color = vec4(vec3(0.38,0.65,0.85)*light,1.0);
}
)GLSL";
    QString error;
    GLuint vs = compileShader(gl, GL_VERTEX_SHADER, vertexSource, error);
    GLuint fs = vs ? compileShader(gl, GL_FRAGMENT_SHADER, fragmentSource, error) : 0;
    if (!vs || !fs) {
        result["reason"] = "Shader compilation failed: " + error;
        return result;
    }
    const GLuint program = gl.glCreateProgram();
    if (!program) { result["reason"] = "Cannot allocate program"; return result; }
    gl.glAttachShader(program, vs);
    gl.glAttachShader(program, fs);
    gl.glLinkProgram(program);
    GLint linked = 0;
    gl.glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) { result["reason"] = "Shader link failed"; return result; }
    gl.glUseProgram(program);
    const GLint matrixLocation = gl.glGetUniformLocation(program, "viewProjection");
    if (matrixLocation < 0) { result["reason"] = "Missing viewProjection uniform"; return result; }

    // Same physical dimensions, spacing, tilts and distinct focus parameters
    // as the scripted benchmark. Synthetic two-triangle panels, not a
    // conversion of the actual Tonatiuh scientific scene or its tessellation.
    const GLfloat vertices[] = {-3.f,-2.14f, 3.f,-2.14f, 3.f,2.14f,
                                -3.f,-2.14f, 3.f,2.14f, -3.f,2.14f};
    const int columns = int(std::ceil(std::sqrt(double(count))));
    const int rows = (count + columns - 1) / columns;
    const double pi = std::acos(-1.);
    std::vector<Instance> instances;
    instances.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double a = (10 + 5*(i%5))*pi/180.;
        instances.push_back(Instance{float(8.*(i%columns-(columns-1)/2.)),
            float(8.*(i/columns-(rows-1)/2.)), float(std::sin(a)), float(std::cos(a)),
            parabolic ? float(1./(100.+i*.01)) : 0.f});
    }
    GLuint vao = 0, buffers[2] = {};
    gl.glGenVertexArrays(1, &vao);
    gl.glBindVertexArray(vao);
    gl.glGenBuffers(2, buffers);
    gl.glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    gl.glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    gl.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    gl.glEnableVertexAttribArray(0);
    gl.glBindBuffer(GL_ARRAY_BUFFER, buffers[1]);
    gl.glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(instances.size()*sizeof(Instance)),
                    instances.data(), GL_STATIC_DRAW);
    gl.glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), nullptr);
    gl.glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Instance),
                             reinterpret_cast<const void*>(4*sizeof(GLfloat)));
    gl.glVertexAttribDivisor(1, 1);
    gl.glVertexAttribDivisor(2, 1);

    // Explicit, single-sample RGBA8 + depth FBO. No swap or vsync.
    GLuint fbo = 0, color = 0, depth = 0;
    gl.glGenFramebuffers(1, &fbo);
    gl.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl.glGenTextures(1, &color);
    gl.glBindTexture(GL_TEXTURE_2D, color);
    gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    gl.glGenRenderbuffers(1, &depth);
    gl.glBindRenderbuffer(GL_RENDERBUFFER, depth);
    gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    if (gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
        gl.glGetError() != GL_NO_ERROR) {
        result["reason"] = "GL buffer or framebuffer setup failed"; return result;
    }
    gl.glViewport(0, 0, width, height);
    gl.glEnable(GL_DEPTH_TEST);
    gl.glDisable(GL_BLEND);
    gl.glDisable(GL_DITHER);
    gl.glDisable(GL_CULL_FACE);
    gl.glClearColor(0, 0, 0, 1);
    gl.glPixelStorei(GL_PACK_ALIGNMENT, 1);
    const float radius = float(8.*columns*1.5);
    QByteArray pixelsA(width*height*4, '\0'), pixelsB(width*height*4, '\0');
    QJsonArray samples;
    for (int frame = -4; frame < frames; ++frame) {
        const double a = 2.*pi*(frame+4)/frames;
        QMatrix4x4 projection, view;
        projection.perspective(45.f, float(width)/height, radius*.01f, radius*5.f);
        view.lookAt(QVector3D(radius*std::sin(a), -radius*std::cos(a), .7f*radius),
                    QVector3D(0,0,0), QVector3D(0,0,1));
        const QMatrix4x4 matrix = projection*view;
        gl.glUniformMatrix4fv(matrixLocation, 1, GL_FALSE, matrix.constData());
        qint64 individualNs = 0, instancedNs = 0;
        // Pair order alternates; GPU completion timed, readback excluded.
        for (int pass = 0; pass < 2; ++pass) {
            const bool batched = (pass == 1) != ((frame+4)%2 == 1);
            gl.glFinish();
            QElapsedTimer timer;
            timer.start();
            gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (batched) {
                gl.glEnableVertexAttribArray(1);
                gl.glEnableVertexAttribArray(2);
                gl.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, count);
            } else {
                gl.glDisableVertexAttribArray(1);
                gl.glDisableVertexAttribArray(2);
                for (const Instance& instance : instances) {
                    gl.glVertexAttrib4f(1, instance.x, instance.y, instance.sine, instance.cosine);
                    gl.glVertexAttrib1f(2, instance.inverseFocus);
                    gl.glDrawArrays(GL_TRIANGLES, 0, 6);
                }
            }
            gl.glFinish();
            const qint64 ns = timer.nsecsElapsed();
            if (batched) instancedNs = ns; else individualNs = ns;
            if (frame >= 0)
                gl.glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                                batched ? pixelsB.data() : pixelsA.data());
        }
        if (gl.glGetError() != GL_NO_ERROR) {
            result["reason"] = "GL rendering or readback error"; return result;
        }
        if (frame < 0) continue;
        int visible = 0, different = 0;
        for (int p = 0; p < pixelsA.size(); p += 4) {
            if (pixelsA[p] || pixelsA[p+1] || pixelsA[p+2]) ++visible;
            if (pixelsA[p] != pixelsB[p] || pixelsA[p+1] != pixelsB[p+1] ||
                pixelsA[p+2] != pixelsB[p+2] || pixelsA[p+3] != pixelsB[p+3]) ++different;
        }
        samples.append(QJsonObject{{"individual_ns", double(individualNs)},
            {"instanced_ns", double(instancedNs)}, {"visible_pixels", visible},
            {"different_pixels", different}, {"instanced_first", (frame+4)%2 == 1}});
        result["samples"] = samples;
        if (visible < width*height/100 || different || individualNs <= 0 || instancedNs <= 0) {
            result["reason"] = "Nonrepresentative coverage or unequal rendered pixels"; return result;
        }
    }
    result["status"] = "PASS";
    result["individual_draw_calls"] = count;
    result["instanced_draw_calls"] = 1;
    // Unshared context destruction releases every GL allocation, also on failure.
    return result;
}

inline QJsonObject run(QScreen* screen, int count, int frames, int width, int height, bool parabolic)
{
    QJsonObject result{{"status", "UNAVAILABLE"}, {"reason", "Cannot create OpenGL 3.3 desktop context"}};
    QOpenGLContext* previous = QOpenGLContext::currentContext();
    QSurface* previousSurface = previous ? previous->surface() : nullptr;
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOffscreenSurface surface(screen);
    QOpenGLContext context;
    context.setScreen(screen);
    context.setFormat(format);
    if (!context.create()) return result;
    const auto actual = context.format();
    if (context.isOpenGLES() || actual.majorVersion() < 3 ||
        (actual.majorVersion() == 3 && actual.minorVersion() < 3)) {
        result["reason"] = "Desktop OpenGL 3.3 not available"; return result;
    }
    surface.setFormat(actual);
    surface.create();
    if (!surface.isValid() || !context.makeCurrent(&surface)) {
        result["reason"] = "Cannot activate isolated OpenGL surface";
    } else {
        const char* required[] = {"glDrawArraysInstanced", "glVertexAttribDivisor",
            "glGenVertexArrays", "glBindVertexArray"};
        bool supported = true;
        for (const char* name : required)
            if (!context.getProcAddress(name)) supported = false;
        if (supported) {
            auto* gl = context.extraFunctions();
            gl->initializeOpenGLFunctions();
            result = measure(*gl, count, frames, width, height, parabolic);
        } else {
            result["reason"] = "Required OpenGL entry point missing";
        }
        context.doneCurrent();
    }
    if (previous && (!previousSurface || !previous->makeCurrent(previousSurface))) {
        result["status"] = "FAIL";
        result["reason"] = "Could not restore previous viewer context";
    }
    result["context_major"] = actual.majorVersion();
    result["context_minor"] = actual.minorVersion();
    result["context_profile"] = int(actual.profile());
    return result;
}
}
#endif
