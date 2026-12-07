#include "StudioPopup.hpp"
#include "../capture/CaptureSession.hpp"

namespace ss {
class StudioPopup : public geode::Popup {
    static inline StudioPopup* current = nullptr;
    enum Page { Video, Capture, Tools, Always };
    struct Control {
        CCLabelBMFont* text = nullptr;
        CCLayerColor* fill = nullptr;
        CCMenuItemSpriteExtra* item = nullptr;
        float width = 0;
    };
    std::array<std::vector<CCNode*>, 3> pages;
    std::array<Control, 40> controls{};
    bool shaderSafe = true;
    std::array<geode::TextInput*, 9> inputs{};
    std::array<int, 9> inputPages{Video, Video, Video, Video, Capture, Video, Capture, Capture, Capture};
    int page = Video, slot = 1;
    Config draft;
    CCLabelBMFont* summary = nullptr;
    CCLabelBMFont* toolHint = nullptr;
    CCLabelBMFont* renderHint = nullptr;
    CCLabelBMFont* captureHint = nullptr;
    bool autoArm = false;
    void track(CCNode* n, int p) {
        if (p != Always)
            pages[p].push_back(n);
    }
    CCLayerColor* rect(float x, float y, float w, float h, ccColor4B color, int p = Always, int z = 1) {
        auto* node = CCLayerColor::create(color, w, h);
        node->setPosition({x, y});
        m_mainLayer->addChild(node, z);
        track(node, p);
        return node;
    }
    CCLabelBMFont* label(const char* value, float x, float y, float scale = .30f, int p = Always,
                         bool left = false, ccColor3B tint = {210, 220, 232}) {
        auto* node = CCLabelBMFont::create(value, "bigFont.fnt");
        node->setScale(scale);
        node->setColor(tint);
        if (left)
            node->setAnchorPoint({0, .5f});
        node->setPosition({x, y});
        m_mainLayer->addChild(node, 3);
        track(node, p);
        return node;
    }
    void panel(float x, float y, float w, float h, int p) {
        rect(x, y, w, h, {52, 72, 93, 255}, p);
        rect(x + 1, y + 1, w - 2, h - 2, {20, 30, 44, 255}, p, 2);
    }
    void button(const char* title, int tag, float x, float y, float w, float h, int p = Always,
                ccColor4B color = {44, 62, 82, 255}, float scale = .34f) {
        auto* node = CCNode::create();
        node->setContentSize({w, h});
        node->setAnchorPoint({.5f, .5f});
        auto* edge = CCLayerColor::create({69, 94, 119, 255}, w, h);
        node->addChild(edge);
        auto* fill = CCLayerColor::create(color, w - 2, h - 2);
        fill->setPosition({1, 1});
        node->addChild(fill);
        auto* text = CCLabelBMFont::create(title, "bigFont.fnt");
        text->limitLabelWidth(w - 10, scale, .17f);
        text->setPosition({w / 2, h / 2});
        node->addChild(text, 2);
        auto* item = CCMenuItemSpriteExtra::create(node, this, menu_selector(StudioPopup::clicked));
        item->setPosition({x, y});
        item->setTag(tag);
        m_buttonMenu->addChild(item);
        track(item, p);
        controls[tag] = {text, fill, item, w};
    }
    void value(int tag, const std::string& str, ccColor3B color = {226, 234, 244}, bool selected = false) {
        auto& v = controls[tag];
        v.text->setString(str.c_str());
        v.text->limitLabelWidth(v.width - 9, .31f, .16f);
        v.text->setColor(color);
        v.fill->setColor(selected ? ccColor3B{36, 87, 94} : ccColor3B{37, 51, 70});
    }
    void toggle(int tag, bool on) {
        value(tag, on ? "ON" : "OFF", on ? ccColor3B{164, 255, 194} : ccColor3B{181, 191, 205}, on);
    }
    void field(size_t i, const char* caption, float x, float y, float w, int p, bool left = false) {
        if (left)
            label(caption, x - w / 2 - 9, y, .26f, p, false);
        else
            label(caption, x, y + 20, .27f, p);
        auto* field = geode::TextInput::create(w, caption);
        field->setCommonFilter(geode::CommonFilter::Uint);
        field->setMaxCharCount(5);
        field->setScale(.76f);
        field->setPosition({x, y});
        m_mainLayer->addChild(field, 4);
        track(field, p);
        inputs[i] = field;
    }
    void rowField(size_t i, const char* caption, float y, float x = 280.f, float width = 76.f) {
        label(caption, 210, y, .27f, Capture, true);
        auto* node = geode::TextInput::create(width, caption);
        node->setCommonFilter(geode::CommonFilter::Uint);
        node->setMaxCharCount(3);
        node->setScale(.70f);
        node->setPosition({x, y});
        m_mainLayer->addChild(node, 4);
        track(node, Capture);
        inputs[i] = node;
    }
    void setPage(int next) {
        page = next;
        for (size_t i = 0; i < pages.size(); ++i)
            for (auto* node : pages[i])
                node->setVisible(int(i) == page);
        for (auto& control : controls)
            if (control.item)
                control.item->setEnabled(control.item->isVisible());
        for (size_t i = 0; i < inputs.size(); ++i) {
            if (inputPages[i] != page)
                unfocus(inputs[i]);
            inputs[i]->setEnabled(inputPages[i] == page);
        }
        for (int i = 0; i < 3; ++i) {
            auto& tab = controls[30 + i];
            tab.fill->setColor(i == page ? ccColor3B{44, 100, 124} : ccColor3B{35, 48, 66});
            tab.text->setColor(i == page ? ccColor3B{190, 247, 255} : ccColor3B{181, 194, 210});
        }
    }
    void refresh() {
        static constexpr const char* codecs[] = {"HEVC NVENC", "H.264 NVENC", "Software H.264",
                                                 "FFV1 lossless", "HEVC NVENC 10-bit"};
        value(3, codecs[int(draft.codec)]);
        toggle(4, !draft.hideHud);
        toggle(5, !draft.hideAudio);
        toggle(6, draft.autoMerge);
        value(13, draft.pbo ? "PBO" : "Sync", {205, 238, 255}, draft.pbo);
        static constexpr const char* aa[] = {"1x", "1.5x", "2x"};
        value(14, shaderSafe ? "N/A" : aa[draft.supersample],
              shaderSafe ? ccColor3B{130, 145, 163} : ccColor3B{226, 234, 244});
        value(25, shaderSafe ? "Shader safe" : "Offscreen", {205, 238, 255}, true);
        bool nvenc = draft.codec == Codec::Hevc || draft.codec == Codec::H264 || draft.codec == Codec::Hevc10;
        value(15, nvenc ? "P" + std::to_string(draft.nvencPreset) : "N/A",
              nvenc ? ccColor3B{226, 234, 244} : ccColor3B{130, 145, 163});
        toggle(22, draft.progress);
        if (shaderSafe)
            value(23, "N/A", {130, 145, 163});
        else
            toggle(23, draft.skipPreview);
        toggle(24, autoArm);
        value(20, draft.motionSamples == 1 ? "OFF" : std::to_string(draft.motionSamples) + "x",
              {205, 238, 255}, draft.motionSamples > 1);
        auto name = Mod::get()->getSettingValue<std::string>("preset-name-" + std::to_string(slot));
        if (name.empty())
            name = "Slot " + std::to_string(slot);
        value(16, std::to_string(slot) + ": " + name);
        auto saved = Mod::get()->getSavedValue<std::string>("user-preset-" + std::to_string(slot), "");
        toolHint->setString(saved.empty() ? "Selected slot is empty"
                                          : "Selected slot contains a saved preset");
        toolHint->limitLabelWidth(350, .27f, .18f);
        updateSummary();
    }
    void updateSummary() {
        auto str = std::string(inputs[0]->getString().c_str()) + " x " + inputs[1]->getString().c_str() +
                   "  /  " + inputs[2]->getString().c_str() + " FPS";
        summary->setString(str.c_str());
        summary->limitLabelWidth(300, .28f, .17f);
        auto readout = shaderSafe ? "Native source / scaled output" : "Full-resolution offscreen output";
        renderHint->setString(readout);
        renderHint->limitLabelWidth(350, .22f, .16f);
        bool motion = draft.motionSamples > 1 && inputs[6]->getString() != "0";
        captureHint->setString(motion ? "Motion blur uses sync readback"
                                      : "PBO available when motion blur is off");
        captureHint->limitLabelWidth(170, .21f, .14f);
    }
    void load(Config c) {
        draft = c;
        int values[] = {c.width,   c.height,  c.fps,   c.quality, c.tail,
                        c.bitrate, c.shutter, c.music, c.effects, 0};
        for (size_t i = 0; i < 9; ++i)
            inputs[i]->setString(std::to_string(values[i]).c_str());
        refresh();
    }
    int number(size_t i) {
        std::string raw = inputs[i]->getString().c_str();
        size_t used = 0;
        int result = std::stoi(raw, &used);
        if (used != raw.size())
            throw std::runtime_error("Invalid number");
        return result;
    }
    Config read() {
        Config c = draft;
        c.width = number(0);
        c.height = number(1);
        c.fps = number(2);
        c.quality = number(3);
        c.tail = number(4);
        c.bitrate = number(5);
        c.shutter = number(6);
        c.music = number(7);
        c.effects = number(8);
        c.validate();
        return c;
    }
    bool apply() {
        if (Session::get().recording())
            return false;
        try {
            auto c = read();
            auto* m = Mod::get();
            m->setSettingValue<int64_t>("width", c.width);
            m->setSettingValue<int64_t>("height", c.height);
            m->setSettingValue<int64_t>("fps", c.fps);
            m->setSettingValue<int64_t>("quality", c.quality);
            m->setSettingValue<int64_t>("tail", c.tail);
            m->setSettingValue<int64_t>("encoder", int(c.codec));
            m->setSettingValue<bool>("hide-hud", c.hideHud);
            m->setSettingValue<bool>("hide-audio-graphics", c.hideAudio);
            m->setSettingValue<bool>("auto-merge", c.autoMerge);
            m->setSettingValue<bool>("pbo", c.pbo);
            m->setSettingValue<bool>("show-progress", c.progress);
            m->setSettingValue<int64_t>("supersample", c.supersample);
            m->setSettingValue<int64_t>("nvenc-preset", c.nvencPreset);
            m->setSettingValue<int64_t>("bitrate-mbps", c.bitrate);
            m->setSettingValue<int64_t>("motion-samples", c.motionSamples == 16  ? 4
                                                          : c.motionSamples == 8 ? 3
                                                          : c.motionSamples == 4 ? 2
                                                          : c.motionSamples == 2 ? 1
                                                                                 : 0);
            m->setSettingValue<int64_t>("motion-shutter", c.shutter);
            m->setSettingValue<int64_t>("music-volume", c.music);
            m->setSettingValue<int64_t>("effects-volume", c.effects);
            m->setSettingValue<bool>("skip-preview", c.skipPreview);
            m->setSettingValue<bool>("auto-arm-audio", autoArm);
            m->setSettingValue<bool>("shader-safe", shaderSafe);
            m->setSettingValue<int64_t>("preset", 3);
            auto saved = m->saveData();
            if (saved.isErr())
                log::warn("Showcase: could not persist settings");
            draft = c;
            refresh();
            log::info("Showcase: applied {}x{} at {} FPS", c.width, c.height, c.fps);
            return true;
        } catch (const std::exception&) {
            FLAlertLayer::create("Invalid settings",
                                 "Even dimensions: 640-7680 x 360-4320. FPS 30-240; CQ 0-35; tail 0-10; "
                                 "bitrate 0-500; shutter and volumes 0-100.",
                                 "OK")
                ->show();
            return false;
        }
    }
    void clicked(CCObject* sender) {
        int tag = static_cast<CCNode*>(sender)->getTag();
        if (tag >= 30 && tag <= 32) {
            setPage(tag - 30);
            return;
        }
        if ((tag >= 0 && tag <= 2) || tag == 27) {
            auto p = preset(tag == 27 ? 0 : tag);
            if (tag == 27) {
                p.width = 2560;
                p.height = 1440;
                p.quality = 17;
            }
            draft.width = p.width;
            draft.height = p.height;
            draft.fps = p.fps;
            draft.quality = p.quality;
            draft.codec = p.codec;
            inputs[0]->setString(std::to_string(p.width).c_str());
            inputs[1]->setString(std::to_string(p.height).c_str());
            inputs[2]->setString(std::to_string(p.fps).c_str());
            inputs[3]->setString(std::to_string(p.quality).c_str());
            refresh();
            return;
        }
        if (tag == 3)
            draft.codec = Codec((int(draft.codec) + 1) % 5);
        else if (tag == 4)
            draft.hideHud = !draft.hideHud;
        else if (tag == 5)
            draft.hideAudio = !draft.hideAudio;
        else if (tag == 6)
            draft.autoMerge = !draft.autoMerge;
        else if (tag == 13)
            draft.pbo = !draft.pbo;
        else if (tag == 14) {
            if (shaderSafe) {
                FLAlertLayer::create("Shader-safe capture",
                                     "This mode records the native game framebuffer and scales to the output "
                                     "resolution. Switch to Offscreen to use SSAA.",
                                     "OK")
                    ->show();
                return;
            }
            draft.supersample = (draft.supersample + 1) % 3;
        } else if (tag == 25)
            shaderSafe = !shaderSafe;
        else if (tag == 15) {
            if (draft.codec == Codec::X264 || draft.codec == Codec::FFV1)
                return;
            draft.nvencPreset = draft.nvencPreset % 7 + 1;
        } else if (tag == 16)
            slot = slot % 3 + 1;
        else if (tag == 20)
            draft.motionSamples = draft.motionSamples == 16 ? 1 : draft.motionSamples * 2;
        else if (tag == 22)
            draft.progress = !draft.progress;
        else if (tag == 23) {
            if (shaderSafe)
                return;
            draft.skipPreview = !draft.skipPreview;
        } else if (tag == 24)
            autoArm = !autoArm;
        else if (tag == 7) {
            if (apply())
                geode::Notification::create("Settings saved", geode::NotificationIcon::Success, 2.f)->show();
            return;
        } else if (tag == 8 || tag == 9) {
            if (!PlayLayer::get()) {
                FLAlertLayer::create("Showcase Studio", "Open a level first.", "OK")->show();
                return;
            }
            if (!apply())
                return;
            Session::get().arm(tag == 9);
            onClose(nullptr);
            FLAlertLayer::create("Showcase Studio",
                                 tag == 8 ? "Video armed. Restart the level with your macro ready."
                                          : "Audio armed. Disable speedhack and restart the same level.",
                                 "OK")
                ->show();
            return;
        } else if (tag == 10) {
            Session::get().stop(false);
            onClose(nullptr);
            return;
        } else if (tag == 11) {
            onClose(nullptr);
            geode::openKeybindsPopup(geode::KeybindCategory::Universal, Mod::get());
            return;
        } else if (tag == 12) {
            if (apply()) {
                onClose(nullptr);
                geode::openSettingsPopup(Mod::get());
            }
            return;
        } else if (tag == 17) {
            try {
                auto* m = Mod::get();
                m->setSavedValue<std::string>("user-preset-" + std::to_string(slot), serializePreset(read()));
                auto saved = m->saveData();
                if (saved.isErr())
                    throw std::runtime_error("Could not save preset to disk");
                refresh();
                FLAlertLayer::create("Preset", "Saved to selected slot.", "OK")->show();
            } catch (const std::exception& e) {
                FLAlertLayer::create("Preset", e.what(), "OK")->show();
            }
            return;
        } else if (tag == 18) {
            try {
                auto saved =
                    Mod::get()->getSavedValue<std::string>("user-preset-" + std::to_string(slot), "");
                if (saved.empty())
                    throw std::runtime_error("This preset slot is empty.");
                load(deserializePreset(saved));
            } catch (const std::exception& e) {
                FLAlertLayer::create("Preset", e.what(), "OK")->show();
            }
            return;
        } else if (tag == 21) {
            Session::get().showHistory();
            return;
        } else if (tag == 26) {
            Session::get().openOutputFolder();
            return;
        } else if (tag == 19) {
            geode::createQuickPopup("Manual merge",
                                    "Merge the last completed pair? The audio offset in Advanced is applied. "
                                    "Originals are retained.",
                                    "Cancel", "Merge", [](FLAlertLayer*, bool yes) {
                                        if (!yes)
                                            return;
                                        auto error = Session::get().mergeLast(true);
                                        FLAlertLayer::create(
                                            "Showcase Studio",
                                            error.empty() ? "Merged successfully." : error.c_str(), "OK")
                                            ->show();
                                    });
            return;
        }
        refresh();
    }
    bool init() {
        if (!geode::Popup::init(400.f, 300.f))
            return false;
        m_bgSprite->setColor({61, 81, 104});
        m_buttonMenu->setPosition({0, 0});
        m_buttonMenu->setAnchorPoint({0, 0});
        m_buttonMenu->ignoreAnchorPointForPosition(false);
        rect(7, 7, 386, 286, {13, 22, 34, 255});
        setTitle("Showcase Studio", "bigFont.fnt", .60f, 19.f);
        label("v0.5.0", 365, 281, .23f, Always, false, {149, 174, 197});
        summary = label("", 200, 260, .26f, Always, false, {155, 217, 235});
        button("Video", 30, 74, 237, 118, 22);
        button("Capture", 31, 200, 237, 118, 22);
        button("Tools", 32, 326, 237, 118, 22);
        panel(15, 159, 370, 61, Video);
        label("QUICK PRESETS", 25, 209, .25f, Video, true, {140, 202, 223});
        label("Capture", 253, 209, .22f, Video);
        button("Shader safe", 25, 329, 209, 99, 17, Video);
        button("1080p60", 0, 65, 183, 82, 22, Video);
        button("1440p60", 27, 155, 183, 82, 22, Video);
        button("4K60", 1, 245, 183, 82, 22, Video);
        button("4K120", 2, 335, 183, 82, 22, Video);
        renderHint = label("", 200, 166, .22f, Video, false, {154, 180, 199});
        panel(15, 94, 370, 59, Video);
        label("OUTPUT", 25, 143, .25f, Video, true, {140, 202, 223});
        field(0, "Width", 53, 110, 73, Video);
        field(1, "Height", 126, 110, 73, Video);
        field(2, "FPS", 199, 110, 64, Video);
        field(3, "CQ / CRF", 270, 110, 65, Video);
        field(5, "Mbps", 344, 110, 65, Video);
        panel(15, 50, 370, 38, Video);
        label("Encoder", 24, 78, .23f, Video, true);
        button("HEVC NVENC", 3, 105, 62, 154, 20, Video);
        label("SSAA", 210, 78, .23f, Video);
        button("1x", 14, 210, 62, 52, 20, Video);
        label("NVENC", 267, 78, .23f, Video);
        button("P6", 15, 267, 62, 52, 20, Video);
        label("Readback", 339, 78, .23f, Video);
        button("Sync", 13, 339, 62, 83, 20, Video);
        panel(15, 50, 180, 170, Capture);
        panel(201, 50, 184, 170, Capture);
        label("CAPTURE OPTIONS", 25, 209, .25f, Capture, true, {140, 202, 223});
        label("AUDIO / MOTION", 211, 209, .25f, Capture, true, {140, 202, 223});
        const char* leftLabels[] = {"Gameplay HUD",  "Audio graphics", "Auto merge",
                                    "Show progress", "Skip preview",   "Auto arm audio"};
        int leftTags[] = {4, 5, 6, 22, 23, 24};
        for (int i = 0; i < 6; ++i) {
            float y = 188 - i * 23;
            label(leftLabels[i], 24, y, .25f, Capture, true);
            button("OFF", leftTags[i], 164, y, 44, 19, Capture);
        }
        rowField(4, "Tail (sec)", 188, 348, 72);
        label("Motion blur", 210, 165, .27f, Capture, true);
        button("OFF", 20, 348, 165, 61, 20, Capture);
        rowField(6, "Shutter %", 142, 348, 72);
        rowField(7, "Music %", 119, 348, 72);
        rowField(8, "Effects %", 96, 348, 72);
        captureHint = label("", 293, 68, .22f, Capture, false, {159, 181, 201});
        panel(15, 137, 370, 83, Tools);
        label("USER PRESETS", 25, 209, .25f, Tools, true, {140, 202, 223});
        button("Slot 1", 16, 98, 184, 145, 24, Tools);
        button("Save preset", 17, 222, 184, 91, 24, Tools);
        button("Load preset", 18, 330, 184, 91, 24, Tools);
        toolHint = label("", 200, 151, .27f, Tools, false, {159, 181, 201});
        panel(15, 50, 370, 81, Tools);
        label("UTILITIES", 25, 120, .25f, Tools, true, {140, 202, 223});
        button("Open folder", 26, 320, 120, 110, 16, Tools);
        button("History", 21, 107, 99, 160, 23, Tools);
        button("Merge last", 19, 293, 99, 160, 23, Tools);
        button("Keybinds", 11, 107, 70, 160, 23, Tools);
        button("Advanced / paths", 12, 293, 70, 160, 23, Tools);
        rect(15, 44, 370, 1, {65, 89, 113, 255});
        button("Apply", 7, 51, 26, 70, 27, Always, {47, 66, 85, 255});
        button("Arm video", 8, 144, 26, 108, 27, Always, {25, 102, 77, 255}, .38f);
        button("Arm audio", 9, 261, 26, 108, 27, Always, {31, 81, 120, 255}, .38f);
        button(Session::get().armed() ? "Disarm" : "Close", 10, 350, 26, 67, 27, Always, {73, 53, 67, 255});
        autoArm = Mod::get()->getSettingValue<bool>("auto-arm-audio");
        shaderSafe = Mod::get()->getSettingValue<bool>("shader-safe");
        try {
            load(settings());
        } catch (...) {
            load(preset(2));
        }
        for (size_t i = 0; i < 3; ++i)
            inputs[i]->setCallback([this](std::string const&) { updateSummary(); });
        inputs[6]->setCallback([this](std::string const&) { updateSummary(); });
        setPage(Video);
        return true;
    }
    ~StudioPopup() override {
        if (current == this)
            current = nullptr;
    }

public:
    static void open() {
        if (current || Session::get().recording())
            return;
        auto* p = new StudioPopup;
        if (p->init()) {
            p->autorelease();
            current = p;
            p->show();
        } else
            delete p;
    }
};
} // namespace ss

void ss::openStudio() {
    StudioPopup::open();
}
