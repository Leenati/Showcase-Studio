#include <Geode/modify/CCRenderTexture.hpp>

#include "../capture/CaptureSession.hpp"

// clang-format off: Geode's $modify class syntax is not parsed as a class by clang-format 18.
class $modify(SSRenderTexture, CCRenderTexture) {
    void end() {
        CCRenderTexture::end();

        if (ss::offscreenVisit && ss::outerCaptureFbo) {
            GLint framebuffer = 0;
            glGetIntegerv(ss::gl::FRAMEBUFFER_BINDING, &framebuffer);
            if (GLuint(framebuffer) == ss::outerCaptureFbo) {
                glViewport(0, 0, ss::outerCaptureW, ss::outerCaptureH);
            }
        }
    }
};
// clang-format on
