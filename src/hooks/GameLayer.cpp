#include <Geode/modify/GJBaseGameLayer.hpp>

#include "../capture/CaptureSession.hpp"

// clang-format off: Geode's $modify class syntax is not parsed as a class by clang-format 18.
class $modify(SSBase, GJBaseGameLayer) {
    void visit() {
        auto& session = ss::Session::get();
        if (session.skipPreview(this)) {
            return;
        }
        if (!session.nativeVisit(this)) {
            GJBaseGameLayer::visit();
            return;
        }

        GLint source = 0;
        GLint viewport[4]{};
        GLint samples = 0;
        glGetIntegerv(ss::gl::FRAMEBUFFER_BINDING, &source);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(0x80A9, &samples);

        auto* hud = m_uiLayer;
        const bool visible = hud && hud->isVisible();
        const bool hideHud = session.hideNativeHud();
        if (hideHud && hud) {
            hud->setVisible(false);
        }

        GJBaseGameLayer::visit();

        if (hideHud && hud) {
            hud->setVisible(visible);
        }
        if (session.nativeVisit(this)) {
            session.captureNative(source, viewport, samples);
        }
    }
};
// clang-format on
