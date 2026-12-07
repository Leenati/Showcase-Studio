#pragma once
#include "../StudioCommon.hpp"
#include "../Process.hpp"

namespace ss {
// Dynamically load modern GL entry points from the active game context, independently of GLEW linkage.
namespace gl {
constexpr GLenum FRAMEBUFFER = 0x8D40, FRAMEBUFFER_BINDING = 0x8CA6, RENDERBUFFER = 0x8D41,
                 RENDERBUFFER_BINDING = 0x8CA7, COLOR_ATTACHMENT0 = 0x8CE0, DEPTH_STENCIL_ATTACHMENT = 0x821A,
                 DEPTH24_STENCIL8 = 0x88F0, COMPLETE = 0x8CD5, RGBA8 = 0x8058, PACK_BUFFER = 0x88EB,
                 PACK_BUFFER_BINDING = 0x88ED, READ_FRAMEBUFFER = 0x8CA8, DRAW_FRAMEBUFFER = 0x8CA9,
                 READ_BINDING = 0x8CAA;
template <class T>
T load(const char* n) {
    auto p = wglGetProcAddress(n);
    auto val = reinterpret_cast<uintptr_t>(p);
    if (val <= 3 || val == uintptr_t(-1))
        throw std::runtime_error(std::string("Missing OpenGL function: ") + n);
    return reinterpret_cast<T>(p);
}
using Gen = void(APIENTRY*)(GLsizei, GLuint*);
using Del = void(APIENTRY*)(GLsizei, const GLuint*);
using Bind = void(APIENTRY*)(GLenum, GLuint);
using TexAttach = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using RBStorage = void(APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei);
using RBAttach = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint);
using Check = GLenum(APIENTRY*)(GLenum);
struct API {
    Gen genF, genR;
    Del delF, delR;
    Bind bindF, bindR, bindBuffer;
    TexAttach attachT;
    RBStorage storageR;
    RBAttach attachR;
    Check check;
    API()
        : genF(load<Gen>("glGenFramebuffers")),
          genR(load<Gen>("glGenRenderbuffers")),
          delF(load<Del>("glDeleteFramebuffers")),
          delR(load<Del>("glDeleteRenderbuffers")),
          bindF(load<Bind>("glBindFramebuffer")),
          bindR(load<Bind>("glBindRenderbuffer")),
          bindBuffer(load<Bind>("glBindBuffer")),
          attachT(load<TexAttach>("glFramebufferTexture2D")),
          storageR(load<RBStorage>("glRenderbufferStorage")),
          attachR(load<RBAttach>("glFramebufferRenderbuffer")),
          check(load<Check>("glCheckFramebufferStatus")) {}
};
}  // namespace gl
class Target {
    std::unique_ptr<gl::API> api;
    GLuint fbo = 0, tex = 0, depth = 0, resolveFbo = 0, resolveTex = 0, nativeFbo = 0, nativeTex = 0;
    int nativeW = 0, nativeH = 0;
    int w = 0, h = 0, rw = 0, rh = 0;
    using BufferData = void(APIENTRY*)(GLenum, std::ptrdiff_t, const void*, GLenum);
    using MapBufferRange = void*(APIENTRY*)(GLenum, std::ptrdiff_t, std::ptrdiff_t, GLbitfield);
    using UnmapBuffer = GLboolean(APIENTRY*)(GLenum);
    using Blit = void(APIENTRY*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
    gl::Gen genBuffers = nullptr;
    gl::Del delBuffers = nullptr;
    BufferData bufferData = nullptr;
    MapBufferRange mapBuffer = nullptr;
    UnmapBuffer unmapBuffer = nullptr;
    Blit blit = nullptr;
    std::array<GLuint, 3> buffers {};
    size_t head = 0, pending = 0;
    bool async = false, native = false;
    TemporalAccumulator temporal;
    std::vector<unsigned char> temporalFrame;
    int samples = 1;
    size_t bytes() const { return size_t(w) * h * 4; }
    void colorTexture(GLuint& t, int width, int height) {
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, gl::RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        api->attachT(gl::FRAMEBUFFER, gl::COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    }
    // Read the oldest PBO first. Mapping too early would stall the GPU and defeat triple buffering.
    void collect(Process& encoder) {
        if (!pending)
            return;
        auto pixels = encoder.acquire(bytes());
        GLint saved = 0;
        glGetIntegerv(gl::PACK_BUFFER_BINDING, &saved);
        api->bindBuffer(gl::PACK_BUFFER, buffers[head]);
        auto* p = mapBuffer(gl::PACK_BUFFER, 0, std::ptrdiff_t(bytes()), 0x0001);
        if (!p) {
            api->bindBuffer(gl::PACK_BUFFER, saved);
            throw std::runtime_error("PBO mapping failed; use Compatibility mode");
        }
        std::memcpy(pixels.data(), p, bytes());
        auto ok = unmapBuffer(gl::PACK_BUFFER);
        api->bindBuffer(gl::PACK_BUFFER, saved);
        if (!ok)
            throw std::runtime_error("PBO data invalid; use Compatibility mode");
        head = (head + 1) % buffers.size();
        --pending;
        encoder.push(std::move(pixels));
    }

public:
    bool asynchronous() const { return async; }
    size_t pendingFrames() const { return pending; }
    uint64_t allocatedGpuBytes() const {
        uint64_t total = 0;
        auto imageBytes = [](int width, int height) { return uint64_t(width) * height * 4; };
        if (tex)
            total += imageBytes(rw, rh);
        if (depth)
            total += imageBytes(rw, rh);
        if (resolveTex)
            total += imageBytes(w, h);
        if (nativeTex)
            total += imageBytes(nativeW, nativeH);
        for (auto b : buffers)
            if (b)
                total += bytes();
        return total;
    }
    void close() {
        if (api) {
            if (delBuffers && std::any_of(buffers.begin(), buffers.end(), [](GLuint b) { return b != 0; }))
                delBuffers(GLsizei(buffers.size()), buffers.data());
            if (depth)
                api->delR(1, &depth);
            if (fbo)
                api->delF(1, &fbo);
            if (resolveFbo)
                api->delF(1, &resolveFbo);
            if (nativeFbo)
                api->delF(1, &nativeFbo);
            if (tex)
                glDeleteTextures(1, &tex);
            if (resolveTex)
                glDeleteTextures(1, &resolveTex);
            if (nativeTex)
                glDeleteTextures(1, &nativeTex);
        }
        buffers = {};
        head = pending = 0;
        async = false;
        native = false;
        nativeFbo = nativeTex = 0;
        nativeW = nativeH = 0;
        temporal = TemporalAccumulator {};
        std::vector<unsigned char>().swap(temporalFrame);
        samples = 1;
        depth = fbo = tex = resolveFbo = resolveTex = 0;
        api.reset();
    }
    void open(Config c, bool nativeCapture) {
        close();
        native = nativeCapture;
        samples = c.samples();
        api = std::make_unique<gl::API>();
        w = c.width;
        h = c.height;
        rw = native ? w : c.renderWidth();
        rh = native ? h : c.renderHeight();
        GLint max = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
        GLint maxR = 0;
        glGetIntegerv(0x84E8, &maxR);
        if (rw > max || rh > max || rw > maxR || rh > maxR)
            throw std::runtime_error("Supersampling exceeds GPU texture or renderbuffer limit");
        if (native || rw != w || rh != h)
            blit = gl::load<Blit>("glBlitFramebuffer");
        GLint draw = 0, read = 0, oldTex = 0, oldR = 0, oldPack = 0;
        glGetIntegerv(gl::FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(gl::READ_BINDING, &read);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTex);
        glGetIntegerv(gl::RENDERBUFFER_BINDING, &oldR);
        glGetIntegerv(gl::PACK_BUFFER_BINDING, &oldPack);
        // Clear stale errors before checking allocation; always restore bindings below.
        for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {
        }
        api->genF(1, &fbo);
        api->bindF(gl::FRAMEBUFFER, fbo);
        colorTexture(tex, rw, rh);
        api->genR(1, &depth);
        api->bindR(gl::RENDERBUFFER, depth);
        api->storageR(gl::RENDERBUFFER, gl::DEPTH24_STENCIL8, rw, rh);
        api->attachR(gl::FRAMEBUFFER, gl::DEPTH_STENCIL_ATTACHMENT, gl::RENDERBUFFER, depth);
        auto status = api->check(gl::FRAMEBUFFER);
        if (status == gl::COMPLETE && (rw != w || rh != h)) {
            api->genF(1, &resolveFbo);
            api->bindF(gl::FRAMEBUFFER, resolveFbo);
            colorTexture(resolveTex, w, h);
            status = api->check(gl::FRAMEBUFFER);
        }
        auto allocError = glGetError();
        // Motion blur needs the individual samples on the CPU before the next output frame.
        if (status == gl::COMPLETE && allocError == GL_NO_ERROR && c.pbo && samples == 1) {
            try {
                genBuffers = gl::load<gl::Gen>("glGenBuffers");
                delBuffers = gl::load<gl::Del>("glDeleteBuffers");
                bufferData = gl::load<BufferData>("glBufferData");
                mapBuffer = gl::load<MapBufferRange>("glMapBufferRange");
                unmapBuffer = gl::load<UnmapBuffer>("glUnmapBuffer");
                genBuffers(GLsizei(buffers.size()), buffers.data());
                for (auto b : buffers) {
                    if (!b)
                        throw std::runtime_error("PBO allocation failed");
                    api->bindBuffer(gl::PACK_BUFFER, b);
                    bufferData(gl::PACK_BUFFER, std::ptrdiff_t(bytes()), nullptr, 0x88E1);
                }
                if (glGetError() != GL_NO_ERROR)
                    throw std::runtime_error("PBO allocation failed");
                async = true;
            } catch (const std::exception& e) {
                if (delBuffers && std::any_of(buffers.begin(), buffers.end(), [](GLuint b) { return b != 0; }))
                    delBuffers(GLsizei(buffers.size()), buffers.data());
                buffers = {};
                async = false;
                for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {
                }
                log::warn("Showcase: PBO unavailable, using Compatibility: {}", e.what());
            }
        }
        api->bindBuffer(gl::PACK_BUFFER, oldPack);
        api->bindF(gl::DRAW_FRAMEBUFFER, draw);
        api->bindF(gl::READ_FRAMEBUFFER, read);
        api->bindR(gl::RENDERBUFFER, oldR);
        glBindTexture(GL_TEXTURE_2D, oldTex);
        if (status != gl::COMPLETE || allocError != GL_NO_ERROR) {
            close();
            throw std::runtime_error("Offscreen framebuffer allocation failed; lower supersampling or resolution");
        }
    }
    void frame(PlayLayer* layer, bool hideHud, Process& encoder, bool lastSample = true) {
        if (async && pending == buffers.size())
            collect(encoder);
        std::vector<unsigned char> pixels;
        if (!async) {
            if (samples > 1) {
                pixels.swap(temporalFrame);
                if (pixels.empty())
                    pixels = encoder.acquire(bytes());
                else
                    pixels.resize(bytes());
            } else
                pixels = encoder.acquire(bytes());
        }
        GLint draw = 0, read = 0, vp[4] {}, pack = 0, packBuffer = 0, rowLength = 0, skipRows = 0, skipPixels = 0;
        GLfloat clear[4] {};
        GLboolean color[4] {}, depthMask {};
        auto scissor = glIsEnabled(GL_SCISSOR_TEST);
        glGetIntegerv(gl::FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(gl::READ_BINDING, &read);
        glGetIntegerv(GL_VIEWPORT, vp);
        glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
        glGetIntegerv(gl::PACK_BUFFER_BINDING, &packBuffer);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
        glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        glGetBooleanv(GL_COLOR_WRITEMASK, color);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        api->bindF(gl::FRAMEBUFFER, fbo);
        glViewport(0, 0, rw, rh);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        auto* hud = layer->m_uiLayer;
        bool wasVisible = hud && hud->isVisible();
        if (hideHud && hud)
            hud->setVisible(false);
        {
            // Some levels use nested render textures. The render-texture hook needs to know our outer viewport.
            struct Guard {
                Guard(GLuint f, int w, int h) {
                    offscreenVisit = true;
                    outerCaptureFbo = f;
                    outerCaptureW = w;
                    outerCaptureH = h;
                }
                ~Guard() {
                    offscreenVisit = false;
                    outerCaptureFbo = 0;
                }
            } guard(fbo, rw, rh);
            layer->visit();
        }
        if (hideHud && hud)
            hud->setVisible(wasVisible);
        api->bindF(gl::READ_FRAMEBUFFER, fbo);
        // Downsample on the GPU so the encoder only receives the requested output resolution.
        if (resolveFbo) {
            glDisable(GL_SCISSOR_TEST);
            api->bindF(gl::DRAW_FRAMEBUFFER, resolveFbo);
            blit(0, 0, rw, rh, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            api->bindF(gl::READ_FRAMEBUFFER, resolveFbo);
        }
        api->bindBuffer(gl::PACK_BUFFER, async ? buffers[(head + pending) % buffers.size()] : 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, async ? nullptr : pixels.data());
        auto err = glGetError();
        api->bindBuffer(gl::PACK_BUFFER, packBuffer);
        glPixelStorei(GL_PACK_ALIGNMENT, pack);
        glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
        glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
        api->bindF(gl::DRAW_FRAMEBUFFER, draw);
        api->bindF(gl::READ_FRAMEBUFFER, read);
        glViewport(vp[0], vp[1], vp[2], vp[3]);
        if (scissor)
            glEnable(GL_SCISSOR_TEST);
        else
            glDisable(GL_SCISSOR_TEST);
        glColorMask(color[0], color[1], color[2], color[3]);
        glDepthMask(depthMask);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        if (err != GL_NO_ERROR)
            throw std::runtime_error("OpenGL error during capture: " + std::to_string(err));
        if (async)
            ++pending;
        else if (samples > 1) {
            temporal.add(pixels);
            if (lastSample) {
                temporal.finish(pixels);
                encoder.push(std::move(pixels));
            } else
                temporalFrame.swap(pixels);
        } else
            encoder.push(std::move(pixels));
    }
    // Read the original game-layer draw before sibling overlays are rendered.
    // Preserve the game's own shader textures and viewport; scale the completed native frame.
    void nativeFrame(GLint source, const GLint* viewport, GLint sourceSamples, Process& encoder, bool lastSample) {
        if (viewport[2] <= 0 || viewport[3] <= 0)
            throw std::runtime_error("Native capture has no valid viewport");
        if (async && pending == buffers.size())
            collect(encoder);
        std::vector<unsigned char> pixels;
        if (!async) {
            if (samples > 1) {
                pixels.swap(temporalFrame);
                if (pixels.empty())
                    pixels = encoder.acquire(bytes());
                else
                    pixels.resize(bytes());
            } else
                pixels = encoder.acquire(bytes());
        }
        GLint draw = 0, read = 0, oldTex = 0, pack = 0, packBuffer = 0, rowLength = 0, skipRows = 0, skipPixels = 0;
        auto scissor = glIsEnabled(GL_SCISSOR_TEST);
        glGetIntegerv(gl::FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(gl::READ_BINDING, &read);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTex);
        glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
        glGetIntegerv(gl::PACK_BUFFER_BINDING, &packBuffer);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
        glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);
        for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {
        }
        glDisable(GL_SCISSOR_TEST);
        GLenum error = GL_NO_ERROR;
        GLint x = viewport[0], y = viewport[1], sw = viewport[2], sh = viewport[3];
        GLuint input = GLuint(source);
        // Multisampled color must first be resolved at its original size.
        if (sourceSamples > 0) {
            if (nativeW != sw || nativeH != sh || !nativeFbo) {
                if (nativeFbo)
                    api->delF(1, &nativeFbo);
                if (nativeTex)
                    glDeleteTextures(1, &nativeTex);
                nativeFbo = nativeTex = 0;
                nativeW = sw;
                nativeH = sh;
                api->genF(1, &nativeFbo);
                api->bindF(gl::FRAMEBUFFER, nativeFbo);
                colorTexture(nativeTex, sw, sh);
                if (api->check(gl::FRAMEBUFFER) != gl::COMPLETE)
                    error = 0x0506;
            }
            if (error == GL_NO_ERROR) {
                api->bindF(gl::READ_FRAMEBUFFER, input);
                api->bindF(gl::DRAW_FRAMEBUFFER, nativeFbo);
                blit(x, y, x + sw, y + sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                input = nativeFbo;
                x = y = 0;
            }
        }
        if (error == GL_NO_ERROR) {
            api->bindF(gl::READ_FRAMEBUFFER, input);
            api->bindF(gl::DRAW_FRAMEBUFFER, fbo);
            blit(x, y, x + sw, y + sh, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            api->bindF(gl::READ_FRAMEBUFFER, fbo);
            api->bindBuffer(gl::PACK_BUFFER, async ? buffers[(head + pending) % buffers.size()] : 0);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glPixelStorei(GL_PACK_ROW_LENGTH, 0);
            glPixelStorei(GL_PACK_SKIP_ROWS, 0);
            glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, async ? nullptr : pixels.data());
            error = glGetError();
        }
        api->bindBuffer(gl::PACK_BUFFER, packBuffer);
        glPixelStorei(GL_PACK_ALIGNMENT, pack);
        glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
        glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
        glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
        api->bindF(gl::DRAW_FRAMEBUFFER, draw);
        api->bindF(gl::READ_FRAMEBUFFER, read);
        glBindTexture(GL_TEXTURE_2D, oldTex);
        if (scissor)
            glEnable(GL_SCISSOR_TEST);
        else
            glDisable(GL_SCISSOR_TEST);
        if (error != GL_NO_ERROR)
            throw std::runtime_error("Native framebuffer capture failed: " + std::to_string(error));
        if (async)
            ++pending;
        else if (samples > 1) {
            temporal.add(pixels);
            if (lastSample) {
                temporal.finish(pixels);
                encoder.push(std::move(pixels));
            } else
                temporalFrame.swap(pixels);
        } else
            encoder.push(std::move(pixels));
    }
    // The last few frames can still be in the PBO ring when the level ends.
    void flush(Process& encoder) {
        while (pending)
            collect(encoder);
    }
};
}  // namespace ss
