#include <Geode/loader/ModEvent.hpp>
#include <Geode/loader/SettingV3.hpp>

#include "capture/CaptureSession.hpp"
#include "ui/StudioPopup.hpp"

$on_mod(Loaded) {
    geode::listenForKeybindSettingPresses(
        "open-menu", [](const geode::Keybind&, bool down, bool repeat, double) {
            if (down && !repeat) {
                ss::openStudio();
            }
        }
    );

    geode::listenForKeybindSettingPresses(
        "stop-capture", [](const geode::Keybind&, bool down, bool repeat, double) {
            if (down && !repeat) {
                ss::Session::get().requestStop();
            }
        }
    );
}
