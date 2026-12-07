#include <Geode/modify/PlayLayer.hpp>

#include "../capture/CaptureSession.hpp"

// clang-format off: Geode's $modify class syntax is not parsed as a class by clang-format 18.
class $modify(SSPlay, PlayLayer) {
    void resetLevel() {
        auto& session = ss::Session::get();
        session.begin(this);
        PlayLayer::resetLevel();
        session.afterReset(this);
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        ss::Session::get().complete(this);
    }

    void onQuit() {
        ss::Session::get().quitLayer(this);
        PlayLayer::onQuit();
    }

    void onExit() {
        ss::Session::get().layerExit(this);
        PlayLayer::onExit();
    }

    void resume() {
        auto& session = ss::Session::get();
        session.startTransition(this);
        PlayLayer::resume();
        session.endTransition(this);
    }

    void pauseGame(bool unfocused) {
        auto& session = ss::Session::get();
        if (session.owns(this) && session.suppressFocusPause(unfocused)) {
            return;
        }

        session.startTransition(this);
        PlayLayer::pauseGame(unfocused);
        session.endTransition(this);

        // Audio must run at normal speed without gaps in the mixer stream.
        if (session.owns(this) && session.audio() && m_isPaused) {
            session.stop(false, unfocused ? "Audio pass lost focus" : "Audio pass paused", true);
        }
    }
};
// clang-format on
