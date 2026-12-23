#if USE_LVGL

#include "crosspad/app/AppRegistrar.hpp"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/components/markdown_view.h"
#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/styles/styles.h"
#include "crosspad-gui/app/App.hpp"
#include "crosspad-gui/twin/app_feed.h"
#include "crosspad-gui/twin/place.h"
#include "crosspad/live/CardWire.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/sampletools/ISampleTools.hpp"
#include "lvgl.h"

#include <cstdio>
#include <cstring>
#include <string>

#if !defined(ESP_PLATFORM) && !defined(ARDUINO)
#include <filesystem>
#include "pc_stubs/PcExePath.hpp"
#endif

/* ── Markdown file locator ───────────────────────────────────────────── */

static bool fileExists(const char* path)
{
    FILE* f = fopen(path, "r");
    if (f) { fclose(f); return true; }
    return false;
}

static std::string findInstructionsFile()
{
#ifndef ESP_PLATFORM
    // Another CrossPad shown here: its own text, which depends on its kit.
    if (crosspad_gui::app_feed::following()) {
        const auto* tools = crosspad::getPlatformServices().sampleTools;
        const std::string p = tools ? tools->cardRoot() + crosspad::live::kCardHelp : std::string();
        if (fileExists(p.c_str())) return p;
    }
#endif

    // First try the platform's asset prefix (works on any platform that
    // mounts assets at a known path, e.g. "/assets/" on ESP-IDF).
    const char* prefix = crosspad_gui::getGuiPlatform().assetPathPrefix();
    if (prefix && prefix[0]) {
        std::string p = std::string(prefix) + "docs/instructions.md";
        if (fileExists(p.c_str())) return p;
    }

    const char* candidates[] = {
#if defined(ESP_PLATFORM)
        // ESP-IDF: LittleFS or SD
        "A:docs/instructions.md",
        "/sdcard/docs/instructions.md",
#elif defined(ARDUINO)
        // Arduino: LittleFS
        "I:/docs/instructions.md",
        "/littlefs/docs/instructions.md",
#else
        // PC / Desktop
        "docs/instructions.md",
        "../docs/instructions.md",
#endif
    };

    for (auto& c : candidates) {
        if (fileExists(c)) return c;
    }

#if !defined(ESP_PLATFORM) && !defined(ARDUINO)
    // Try exe-relative path (distribution bundle)
    namespace fs = std::filesystem;
    const std::string exe = pc_exe_path();
    if (!exe.empty()) {
        const fs::path exeDir = fs::u8path(exe).parent_path();
        auto p = exeDir / ".." / "docs" / "instructions.md";
        std::error_code ec;
        if (fs::exists(p, ec)) return fs::canonical(p, ec).string();
    }
#endif

    return {};
}

/* ── App create / destroy ────────────────────────────────────────────── */

static lv_group_t* s_encoderGroup = nullptr;
static lv_obj_t* s_content = nullptr;
static lv_obj_t* s_backBtn = nullptr;
static App* s_app = nullptr;
static std::string s_path;

constexpr int BACK_BAR_H = 28;

/// The text, and under it the Back button where there is one.
static void show_back_bar(bool on)
{
    lv_obj_t* container = lv_obj_get_parent(s_content);
    lv_obj_set_height(s_content, CP_S(cp_unscale(lv_obj_get_content_height(lv_obj_get_parent(container))) - (on ? BACK_BAR_H : 0)));
    if (on == (s_backBtn != nullptr)) return;
    if (!on) {
        lv_obj_delete(s_backBtn);
        s_backBtn = nullptr;
        return;
    }
    s_backBtn = lv_button_create(container);
    lv_obj_set_size(s_backBtn, CP_S(70), CP_S(BACK_BAR_H - 4));
    lv_obj_align(s_backBtn, LV_ALIGN_BOTTOM_LEFT, CP_S(6), CP_S(-2));
    lv_obj_add_style(s_backBtn, &styleButton, 0);
    lv_obj_add_style(s_backBtn, &styleButtonPressed, LV_STATE_PRESSED);
    lv_obj_t* backLabel = lv_label_create(s_backBtn);
    lv_label_set_text(backLabel, "Back");
    lv_obj_center(backLabel);
    lv_obj_add_event_cb(s_backBtn, [](lv_event_t*) {
        if (s_app) s_app->destroyAppAsync();
    }, LV_EVENT_CLICKED, nullptr);
    lv_group_add_obj(s_encoderGroup, s_backBtn);
}

static void show_text()
{
    s_path = findInstructionsFile();
    if (s_path.empty()) {
        lv_obj_t* lbl = lv_label_create(s_content);
        lv_label_set_text(lbl, "instructions.md not found");
        lv_obj_set_style_text_color(lbl, lv_color_hex(0xFF4444), 0);
        return;
    }
    crosspad_gui::markdown_render_file(s_content, s_path);
    printf("[Instructions] Loaded from %s\n", s_path.c_str());
}

/// For a computer that shows this screen (twin/place.h): the Back button, and
/// how long the text is -- there it may not have come from the CrossPad yet.
static void place(crosspad_gui::Place& p)
{
    static std::string measured;
    static long size = 0;
    if (measured != s_path) {
        measured = s_path;
        size = 0;
        if (FILE* f = fopen(s_path.c_str(), "rb")) {
            if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
            fclose(f);
        }
    }
    bool bar = s_backBtn != nullptr;
    long there = size;
    p.flag(bar);
    p.num(there, 0, 1 << 24);
    if (!p.arrived()) return;
    show_back_bar(bar);
    if (there == size) return;
    if (findInstructionsFile() == s_path) return p.later();
    measured.clear();
    lv_obj_clean(s_content);
    show_text();
}

static lv_obj_t* lv_CreateInstructions(lv_obj_t* parent, App* a)
{
    s_app = a;
    lv_obj_t* container = lv_obj_create(parent);
    lv_obj_set_size(container, CP_S(cp_unscale(lv_obj_get_content_width(parent))),
                    CP_S(cp_unscale(lv_obj_get_content_height(parent))));
    lv_obj_set_style_bg_color(container, lv_color_black(), 0);
    lv_obj_set_style_border_width(container, 0, 0);
    lv_obj_set_style_pad_all(container, 0, 0);
    lv_obj_set_style_radius(container, 0, 0);
    lv_obj_center(container);

    lv_obj_t* content = s_content = lv_obj_create(container);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_align(content, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(content, lv_color_black(), 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, CP_S(8), 0);
    lv_obj_set_style_pad_row(content, CP_S(2), 0);
    lv_obj_set_style_radius(content, 0, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);

    s_encoderGroup = crosspad_gui::nav_group_open();
    crosspad_gui::nav_add_scroll_area(s_encoderGroup, content);

#if defined(ESP_PLATFORM) || defined(ARDUINO)
    show_back_bar(true);
#else
    show_back_bar(false);
#endif
    show_text();
    crosspad_gui::Place::set(place);

    return container;
}

static void lv_DestroyInstructions(lv_obj_t* obj)
{
    crosspad_gui::Place::clear(place);
    crosspad_gui::nav_group_close(s_encoderGroup);
    s_content = s_backBtn = nullptr;
    s_app = nullptr;
    if (obj) lv_obj_delete_async(obj);
}

REGISTER_APP(Instructions, nullptr, "info.png",
             lv_CreateInstructions, lv_DestroyInstructions,
             nullptr, nullptr, nullptr, 0, true)

#endif // USE_LVGL