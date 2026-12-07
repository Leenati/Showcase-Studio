#include <Geode/modify/PauseLayer.hpp>

#include "../StudioCommon.hpp"
#include "../ui/StudioPopup.hpp"

// clang-format off: Geode $modify class syntax.
class $modify(SSPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto* menu = CCMenu::create();
        const auto size = CCDirector::sharedDirector()->getWinSize();
        menu->setPosition({size.width / 2, 36});
        menu->setID("showcase-controls"_spr);

        auto* label = CCLabelBMFont::create("Showcase Studio", "bigFont.fnt");
        label->setScale(.42f);

        auto* button = CCMenuItemSpriteExtra::create(label, this, menu_selector(SSPause::onStudio));
        button->setPosition({0, 0});
        menu->addChild(button);
        addChild(menu, 100);
    }

    void onStudio(CCObject*) {
        ss::openStudio();
    }
};
// clang-format on
