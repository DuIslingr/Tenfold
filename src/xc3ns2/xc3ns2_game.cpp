// SPDX-License-Identifier: GPL-3.0-or-later
// Ficha de Xenoblade Chronicles X (Switch 2 Edition, 2.0.0). main.npdm: "Application", pila 0x100000, prioridad 44,
// core 0, SystemResourceSize 0x6000000 (as in Xenoblade 2 3.0.1). The save sizes are provisional.
#include "../xc3_fov.h"
#include "../xc3_wide.h"
#include "xc3ns2_game.h"
#include "nxrt/monolith/archives.h"
#include "nxrt/services.h"
#include "nxrt/play_defaults.h"

namespace nxrt::games::xc3ns2 {

namespace {
// The settings menu's rows for this game (Gameplay tab). The values are read by src/xc3_detail_distance.h and src/xc3_picture_effects.h.
constexpr play::GameToggle kToggles[] = {{
    .id = "xc3_view_distance", .section = "xc3", .key = "view_distance", .default_val = true,
    .label_zh = "更远的视距", .label_en = "Longer view distance",
    .desc_zh = "角色、敌人、场景和掉落物在更远处保持细节，减少突然出现的物体，过场动画的远景也更清晰。关闭则使用游戏原本的距离。写入 [xc3] view_distance，实时生效。",
    .desc_en = "Characters, enemies, scenery and dropped items keep their detail farther away, so less pops in, and people in the distance in cutscenes "
               "look sharper. Off: the game's own distances. Writes [xc3] view_distance; applies live.",
    .experimental = false,
}, {
    .id = "xc3_depth_of_field", .section = "xc3", .key = "depth_of_field", .default_val = true,
    .label_zh = "景深", .label_en = "Depth of field",
    .desc_zh = "镜头焦点前后的模糊。关闭后画面整体清晰，过场动画也一样。写入 [xc3] depth_of_field，实时生效。",
    .desc_en = "The blur in front of and behind what the camera looks at. Off: everything stays sharp, in cutscenes too. Writes [xc3] depth_of_field; applies live.",
    .experimental = false,
}, {
    .id = "xc3_motion_blur", .section = "xc3", .key = "motion_blur", .default_val = true,
    .label_zh = "动态模糊", .label_en = "Motion blur",
    .desc_zh = "移动的物体和转动镜头时的模糊。写入 [xc3] motion_blur，实时生效。",
    .desc_en = "The blur of things that move, and of the picture when the camera turns. Writes [xc3] motion_blur; applies live.",
    .experimental = false,
}, {
    .id = "xc3_chromatic_aberration", .section = "xc3", .key = "chromatic_aberration", .default_val = true,
    .label_zh = "色差", .label_en = "Chromatic aberration",
    .desc_zh = "画面边缘的彩色镶边。游戏只在部分场景使用。写入 [xc3] chromatic_aberration，实时生效。",
    .desc_en = "The colour fringes towards the edges of the picture. The game uses it in some scenes only. Writes [xc3] chromatic_aberration; applies live.",
    .experimental = false,
}, {
    .id = "xc3_outlines", .section = "xc3", .key = "outlines", .default_val = true,
    .label_zh = "角色描边", .label_en = "Character outlines",
    .desc_zh = "角色周围的深色线条。写入 [xc3] outlines，实时生效。",
    .desc_en = "The dark lines around characters. Writes [xc3] outlines; applies live.",
    .experimental = false,
}};
constexpr play::GameChoiceOption kDetail[] = {{"2", "2 倍", "2x"}, {"3", "3 倍", "3x"}, {"4", "4 倍", "4x"}, {"1.5", "1.5 倍", "1.5x"}};
constexpr play::GameChoiceOption kObjects[] = {{"1", "1 倍（游戏原本）", "1x (the game's own)"}, {"1.5", "1.5 倍", "1.5x"}, {"2", "2 倍", "2x"}, {"3", "3 倍", "3x"}};
constexpr play::GameChoiceOption kItems[] = {{"5", "150 米", "150 m"}, {"3", "90 米", "90 m"}, {"10", "300 米", "300 m"}, {"2", "60 米", "60 m"}, {"1", "30 米（游戏原本）", "30 m (the game's own)"}};
constexpr play::GameChoiceOption kShadows[] = {{"2", "2 倍", "2x"}, {"3", "3 倍", "3x"}, {"1", "1 倍（游戏原本）", "1x (the game's own)"}};
constexpr play::GameChoice kChoices[] = {
    {.id = "xc3_detail_distance", .section = "xc3", .key = "detail_distance", .parent_key = "view_distance",
     .label_zh = "细节距离", .label_en = "Detail distance",
     .desc_zh = "保持细节的距离是游戏原本的几倍，同时允许更多角色使用高细节模型。数值越大，显卡和处理器的负担越重。写入 [xc3] detail_distance，实时生效。",
     .desc_en = "How many times farther than in the original things keep their detail; it also lets more characters use their detailed models at once. "
                "Higher costs more graphics card and processor time. Writes [xc3] detail_distance; applies live.",
     .options = kDetail, .option_count = 4},
    {.id = "xc3_item_distance", .section = "xc3", .key = "item_distance", .parent_key = "view_distance",
     .label_zh = "掉落物显示距离", .label_en = "Items shown up to",
     .desc_zh = "可拾取的物品在多远之内显示为实物，更远则只显示光球。写入 [xc3] item_distance，实时生效。",
     .desc_en = "How far away items to pick up are shown as themselves. Farther away they are only a light. Writes [xc3] item_distance; applies live.",
     .options = kItems, .option_count = 5},
    {.id = "xc3_object_distance", .section = "xc3", .key = "object_distance", .parent_key = "view_distance",
     .label_zh = "物件出现距离", .label_en = "Objects appear from",
     .desc_zh = "以太通道、遗体、墓碑等场景物件从多远处开始出现。实验性：同时存在的物件会更多，如果有物件缺失请调回 1 倍。下次载入区域时生效。写入 [xc3] object_distance。",
     .desc_en = "How far away ether channels, corpses, graves and similar objects appear. Experimental: more of them exist at once, so go back to 1x if "
                "something goes missing. Applies as areas load. Writes [xc3] object_distance.",
     .options = kObjects, .option_count = 4},
    {.id = "xc3_shadow_resolution", .section = "xc3", .key = "shadow_resolution",
     .label_zh = "阴影分辨率", .label_en = "Shadow resolution",
     .desc_zh = "太阳阴影的精细程度是游戏原本的几倍，边缘更清晰、更稳定。2 倍约多用 0.4 GB 内存和显存，3 倍约 1 GB。下次启动游戏时生效。写入 [xc3] shadow_resolution。",
     .desc_en = "How many times finer than in the original the sun's shadows are, with sharper and steadier edges. 2x takes about 0.4 GB more memory, also on "
                "the graphics card, 3x about 1 GB. Applies the next time the game starts. Writes [xc3] shadow_resolution.",
     .options = kShadows, .option_count = 3},
    xc3::fov::kRow,
    xc3::wide::kRow,
};
constexpr play::GameDefaults kPlayDefaults = {.toggles = kToggles, .toggle_count = sizeof kToggles / sizeof kToggles[0], .choices = kChoices, .choice_count = sizeof kChoices / sizeof kChoices[0]};
}  // namespace

const game::Info& data_info() {
    static const game::Info info = [] {
        game::Info g;
        g.id = "xc3ns2";
        g.settings_section = "xc2";     // the section of nxrt.ini that holds this port's settings since its first release
        g.title = "Xenoblade Chronicles 3 (Switch 2 Edition)";
        g.product = "Xenoblade Chronicles 3 NS2 PC";
        g.short_title = "Xenoblade 3";
        g.program_id = 0x010074F013262000ull;
        g.version = "3.0.0";
        g.main_base = 0x7100000000ull;
        // The languages the game has (bdat/<jp gb fr ge it sp cn kr tw>, menu/font/bf3_<..>.wisty): neither US English nor Latin American
        // Spanish. The runtime turns en-US into en-GB and es-419 into es: with those two the game asked for bf3_us and bf3_es, which are not
        // there, and the menu had no font (a black screen).
        g.languages = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 11) | (1u << 12) |
                      (1u << 15) | (1u << 16);
        g.platform = game::Platform::Switch2;
        g.nvn_api_minor = 30;                  // provisional, as in Xenoblade 2
        g.present_interval_hz = 0;
        g.max_fps = 120;                       // src/xc3_frame_rate.h
        g.frame_gen_hudless_default = true;
        g.menu_hide = game::kHideUltrawide | game::kHidePrompts | game::kHideMouseCamera | game::kHideFpsAbovePace;
        g.exe_name = "xc3_boot";
        g.setup_exe_name = "xc3_setup";
        g.launcher_ini = "xc3ns2_launcher.ini";
        g.game_ini = "xc3ns2.ini";
        g.shader_pack = "shader_cache.xc3ns2shc";
        g.save_folder = "Xenoblade3NS2RecompPC";
        g.jc2_mouse_default = "";
        g.play_defaults = &kPlayDefaults;
        return g;
    }();
    return info;
}

namespace {
void title_defaults(services::TitleProfile& p) {
    p.program_id = data_info().program_id;
    p.program_index = 1;            // main.npdm: the Switch 2 Edition is the second program of its title
    p.name = data_info().title;
    p.display_version = data_info().version;
    p.supported_languages = data_info().languages;
    p.account_save_size = 0x4000000;
    p.account_save_journal = 0x4000000;
    p.device_save_size = 0x4000000;
    p.device_save_journal = 0x4000000;
    p.main_thread_stack = 0x100000;
    p.main_thread_priority = 44;
    p.main_thread_core = 0;
    p.system_resource_size = 0x6000000;
    p.firmware = "20.0.0";
    p.user_nickname = "Player";
    p.user_uid_hi = 0x0000000000000001ull;
    p.user_uid_lo = 0x5843334e53325263ull;     // "XC3NS2Rc"
}
}  // namespace

const game::Info& core_info() {
    static const game::Info info = [] {
        game::Info g = data_info();
        g.title_defaults = &title_defaults;
        g.movie_video_decoder = true;
        return g;
    }();
    return info;
}

}  // namespace nxrt::games::xc3ns2

void nxrt_register_game_xc3ns2_core() {
    nxrt::game::set_current(&nxrt::games::xc3ns2::core_info());
    nxrt::monolith::install_archives();
}
