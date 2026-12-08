#include <Geode/modify/CCDirector.hpp>

#include "../capture/CaptureSession.hpp"

// clang-format off: Geode's $modify class syntax is not parsed as a class by clang-format 18.
class $modify(SSDirector, CCDirector) {
    void drawScene() {
        CCDirector::drawScene();
        ss::Session::get().afterDraw();
    }
};
// clang-format on
