#include <Geode/modify/CCScheduler.hpp>

#include "../capture/CaptureSession.hpp"

// clang-format off: Geode's $modify class syntax is not parsed as a class by clang-format 18.
class $modify(SSScheduler, CCScheduler) {
    void update(float dt) {
        auto& session = ss::Session::get();
        session.checkLifecycle();
        const bool captureFrame = session.tickingVideo();
        CCScheduler::update(session.dt(dt));
        session.afterUpdate(captureFrame);
    }
};
// clang-format on
