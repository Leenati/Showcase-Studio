#include "capture/CaptureSession.hpp"
#include "ui/StudioPopup.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCRenderTexture.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCDirector.hpp>

$on_mod(Loaded) {
    geode::listenForKeybindSettingPresses("open-menu",
                                          [](geode::Keybind const&, bool down, bool repeat, double) {
                                              if (down && !repeat)
                                                  ss::openStudio();
                                          });
    geode::listenForKeybindSettingPresses("stop-capture",
                                          [](geode::Keybind const&, bool down, bool repeat, double) {
                                              if (down && !repeat)
                                                  ss::Session::get().requestStop();
                                          });
}

class $modify(SSPlay, PlayLayer){void resetLevel(){auto& s = ss::Session::get();
s.begin(this);
PlayLayer::resetLevel();
s.afterReset(this);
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
    auto& s = ss::Session::get();
    s.startTransition(this);
    PlayLayer::resume();
    s.endTransition(this);
}
void pauseGame(bool unfocused) {
    auto& s = ss::Session::get();
    if (s.owns(this) && s.suppressFocusPause(unfocused))
        return;
    s.startTransition(this);
    PlayLayer::pauseGame(unfocused);
    s.endTransition(this);
    if (s.owns(this) && s.audio() && m_isPaused)
        s.stop(false, unfocused ? "Audio pass lost focus" : "Audio pass paused", true);
}
}
;
class $modify(SSScheduler, CCScheduler){void update(float dt){auto& s = ss::Session::get();
s.checkLifecycle();
bool tick = s.tickingVideo();
CCScheduler::update(s.dt(dt));
s.afterUpdate(tick);
}
}
;
class $modify(SSBase, GJBaseGameLayer){void visit(){auto& session = ss::Session::get();
if (session.skipPreview(this))
    return;
if (!session.nativeVisit(this)) {
    GJBaseGameLayer::visit();
    return;
}
GLint source = 0, viewport[4]{}, samples = 0;
glGetIntegerv(ss::gl::FRAMEBUFFER_BINDING, &source);
glGetIntegerv(GL_VIEWPORT, viewport);
glGetIntegerv(0x80A9, &samples);
auto* hud = this->m_uiLayer;
bool visible = hud && hud->isVisible();
bool hide = session.hideNativeHud();
if (hide && hud)
    hud->setVisible(false);
GJBaseGameLayer::visit();
if (hide && hud)
    hud->setVisible(visible);
if (session.nativeVisit(this))
    session.captureNative(source, viewport, samples);
}
}
;
class $modify(SSRenderTexture, CCRenderTexture){void end(){CCRenderTexture::end();
if (ss::offscreenVisit && ss::outerCaptureFbo) {
    GLint current = 0;
    glGetIntegerv(ss::gl::FRAMEBUFFER_BINDING, &current);
    if (GLuint(current) == ss::outerCaptureFbo)
        glViewport(0, 0, ss::outerCaptureW, ss::outerCaptureH);
}
}
}
;
class $modify(SSDirector, CCDirector){void drawScene(){CCDirector::drawScene();
ss::Session::get().afterDraw();
}
}
;
class $modify(SSPause, PauseLayer){void customSetup(){PauseLayer::customSetup();
auto* menu = CCMenu::create();
auto size = CCDirector::sharedDirector()->getWinSize();
menu->setPosition({size.width / 2, 36});
menu->setID("showcase-controls"_spr);
auto add = [&](const char* title, SEL_MenuHandler callback, float x) {
    auto* label = CCLabelBMFont::create(title, "bigFont.fnt");
    label->setScale(.42f);
    auto* btn = CCMenuItemSpriteExtra::create(label, this, callback);
    btn->setPosition({x, 0});
    menu->addChild(btn);
};
add("Showcase Studio", menu_selector(SSPause::onStudio), 0);
addChild(menu, 100);
}
void onStudio(CCObject*) {
    ss::openStudio();
}
}
;
