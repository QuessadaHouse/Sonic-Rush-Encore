// SPDX-License-Identifier: GPL-3.0-or-later
enum class SonicScene {
    Other,
    Gameplay,
    BossBattle,
    BossVictory,
    StageIntro,
    StageReady,
    BossEntry,
    BossTransition,
    Results,
    Selection,
    ZoneMap,
    ZoneDialog,
    ZonePause,
    ZoneActSelect,
    MainMenu,
    Options,
    CharacterSelect,
    PublisherSplash,
    OpeningAnimation,
    TitleScreen,
    SpecialStageIntro,
    SpecialStagePlay,
    SpecialStageEmeralds,
    ExtraBattle,
    ExtraTransition,
    ExtraFinale,
    ExtraResults,
    ExtraFarewell,
    ExtraTeamAttack,
};

uint32_t sonic_arm9_word(uint32_t address) {
    std::array<uint8_t, 4> bytes{};
    bus_debug_copy(9, address, bytes.data(), bytes.size());
    return uint32_t{bytes[0]} | (uint32_t{bytes[1]} << 8) |
        (uint32_t{bytes[2]} << 16) | (uint32_t{bytes[3]} << 24);
}

SonicScene sonic_current_scene(uint32_t* scene_work = nullptr) {
    // The supported USA revision uses a 256-entry ARM9 task pool.
    // Match both callbacks for tasks in shared overlays. Character select
    // keeps one destructor while swapping its update during menu transitions.
    constexpr struct {
        uint32_t first_update;
        uint32_t last_update;
        uint32_t destroy;
        SonicScene scene;
    } scene_tasks[] = {
        // This overlay task owns the model archive for the boss ascent/descent movie.
        {0x022e04bcu, 0x022e04bcu, 0x022e0588u, SonicScene::BossTransition},
        {0x02047ecdu, 0x02047ecdu, 0x02047d2du, SonicScene::Results},
        {0x02358525u, 0x02359625u, 0x02359d15u, SonicScene::CharacterSelect}, // character select
        {0x022d8c45u, 0x022d8c45u, 0x022d8c31u, SonicScene::MainMenu}, // main menu and Battle Play
        {0x022ce29du, 0x022ce29du, 0x022ce219u, SonicScene::Options},
        {0x022e83bdu, 0x022e83bdu, 0x022e8379u, SonicScene::ZoneMap}, // zone map
        {0x022e0f09u, 0x022e129du, 0x022e0ee1u, SonicScene::ZoneActSelect},
        {0x022e8d61u, 0x022e901du, 0x022e8d5du, SonicScene::ZonePause},
        {0x022eb5d1u, 0x022eb5d1u, 0x022ebe99u, SonicScene::Selection}, // Time Attack select
        {0x022cf5d5u, 0x022cf689u, 0x022cf899u, SonicScene::PublisherSplash},
        {0x022d5c31u, 0x022d6379u, 0x022d682du, SonicScene::OpeningAnimation},
        // 0x022d49a1 owns the title artwork during the exit fade.
        {0x022d49a1u, 0x022d4c29u, 0x022d4d69u, SonicScene::TitleScreen},
    };
    constexpr unsigned task_stride = 0x1c;
    const uint8_t act = bus_debug_read8(9, 0x022c457du);
    const bool boss_timer_stopped = act == 2 &&
        !(bus_debug_read8(9, 0x022c4578u) & 1u);
    std::array<uint8_t, 256 * task_stride> tasks;
    bus_debug_copy(9, 0x022b49a8u, tasks.data(), tasks.size());
    const auto read_task_word = [&](unsigned offset) {
        uint32_t value = 0;
        for (unsigned byte = 0; byte < 4; ++byte)
            value |= uint32_t{tasks[offset + byte]} << (byte * 8);
        return value;
    };
    bool player = false;
    bool stage_intro = false;
    uint32_t boss_epilogue_work = 0;
    // The same cutscene task also plays before a boss. Leaving a fight from
    // the pause menu keeps the native "stage timer running" bit set, so on the
    // next entry that conversation starts with the bit still on.
    uint32_t boss_prologue_work = 0;
    bool extra_team_script = false;
    bool stage_pause = false;
    bool zone_pause = false;
    uint32_t world_map_work = 0;
    SonicScene special_scene = SonicScene::Other;
    SonicScene overlay_scene = SonicScene::Other;
    uint32_t overlay_work = 0;
    for (unsigned task = 0; task < tasks.size(); task += task_stride) {
        const uint32_t update = read_task_word(task + 0x08);
        // The Special Stage stores its work in shared pointers. The finish
        // callback remains live while the successful result fades out.
        const bool active = !(read_task_word(task + 0x14) & 1u);
        // Native Extra pre-score team attack: exact active #BPD sequence
        // script command range, not time since boss death or a pixel guess.
        if (active && update == 0x02058281u && act == 2 &&
            bus_debug_read8(9, 0x022c457cu) == 8u &&
            read_task_word(task + 0x0cu) == 0x020582e5u) {
            const uint32_t w = read_task_word(task + 0x10u);
            if (w >= 0x02000000u && w <= 0x023fffc0u && !(w & 3u) &&
                sonic_arm9_word(w) == 0x02058195u) {
                const uint32_t script = sonic_arm9_word(w + 0x14u);
                const uint32_t cmd = sonic_arm9_word(w + 0x18u);
                const unsigned index = cmd & 0xffffu;
                extra_team_script |= (cmd >> 16) == 0x10u && index >= 7u && index <= 15u &&
                    script >= 0x02000000u && script <= 0x023ffe00u && !(script & 3u) &&
                    sonic_arm9_word(script) == 0x44504223u &&
                    sonic_arm9_word(script+4u) == 0xd4u && sonic_arm9_word(script+8u) == 0xdu &&
                    sonic_arm9_word(script+12u) == 0x10u &&
                    sonic_arm9_word(w+0x1cu) == script+0x14u+index*16u;
            }
        }
        // The Extra score's native exit calls overlay-1 022c66e8,
        // which creates the unique post-score farewell task (0xa0 bytes).
        // Its terminal state changes the update to 022c66c4; do not
        // widen the credits after that handoff.
        if (update == 0x022c6180u && active && act == 2 &&
            bus_debug_read8(9, 0x022c457cu) == 8u &&
            read_task_word(task + 0x0cu) == 0x022c66a8u) {
            const uint32_t farewell = read_task_word(task + 0x10u);
            if (farewell >= 0x02000000u && farewell <= 0x023fff60u && !(farewell & 3u)) {
                if (scene_work) *scene_work = farewell;
                return SonicScene::ExtraFarewell;
            }
        }
        // Extra result is its own overlay-1 task (022fa478 TaskCreate),
        // with no destructor or per-task work. The globally allocated score
        // work holds the exact task pointer at +0xe08.
        if (update == 0x022f9188u && active && act == 2 &&
            bus_debug_read8(9, 0x022c457cu) == 8u &&
            read_task_word(task + 0x0cu) == 0u) {
            const uint32_t result = sonic_arm9_word(0x0231f084u);
            if (result >= 0x02000000u && result <= 0x023ff1c0u && !(result & 3u) &&
                sonic_arm9_word(result + 0xe08u) == 0x022b49a8u + task) {
                if (scene_work) *scene_work = result;
                return SonicScene::ExtraResults;
            }
        }
        if ((update == 0x0230b658u || update == 0x0230bbd8u || update == 0x0230bc70u) &&
            active && read_task_word(task + 0x0c) == 0 &&
            read_task_word(task + 0x18) == 0x5000u) {
            if (update == 0x0230b658u) {
                special_scene = SonicScene::SpecialStageIntro;
                if (scene_work) *scene_work = sonic_arm9_word(0x0231f5c0u);
            } else {
                const uint32_t result = sonic_arm9_word(0x0231f5bcu);
                const bool result_live = result >= 0x02000000u &&
                    result <= 0x023ff428u && !(result & 3u);
                // The success cutscene initializes this counter after
                // the emerald pose. Failed attempts leave it at -1.
                const uint32_t wheel_frame = result_live
                    ? sonic_arm9_word(result + 0xbd4u) : ~0u;
                special_scene = wheel_frame <= 0x302u ? SonicScene::SpecialStageEmeralds
                                                      : SonicScene::SpecialStagePlay;
            }
            continue;
        }
        const bool stage_object = (update & ~1u) == 0x0206c3d0u;
        const bool intro_controller = update == 0x0205ec5cu;
        const bool boss_cutscene = act == 2 && update == 0x020486b9u;
        const bool victory_cutscene = boss_timer_stopped && boss_cutscene;
        const uint32_t destroy = read_task_word(task + 0x0c);
        stage_pause |= active && destroy == 0x02055878u;
        const auto* match = std::find_if(std::begin(scene_tasks), std::end(scene_tasks),
            [update](const auto& entry) {
                return entry.first_update <= update && update <= entry.last_update;
            });
        if (!stage_object && !intro_controller && !boss_cutscene &&
            match == std::end(scene_tasks)) continue;
        const uint32_t data = read_task_word(task + 0x10);
        if (data < 0x02000000u || data >= 0x02400000u || (data & 3u)) continue;
        if (stage_object) {
            player = true;
        } else if (intro_controller) {
            // The stage intro sets this flag in the same routine that
            // restores the player actions and starts the stage timer.
            if (data <= 0x023ffb74u && destroy == 0x0205eb68u &&
                !(bus_debug_read8(9, data + 0x48bu) & 0x20u))
                stage_intro = true;
        } else if (victory_cutscene) {
            if (destroy == 0x02048731u &&
                (active || bus_debug_read8(9, 0x022c457cu) != 8u)) boss_epilogue_work = data;
        } else if (boss_cutscene) {
            if (active && destroy == 0x02048731u) boss_prologue_work = data;
        } else if (destroy == match->destroy) {
            if (match->scene == SonicScene::BossTransition) {
                if (scene_work) *scene_work = data;
                return match->scene;
            }
            if (active && (match->scene == SonicScene::ZoneActSelect ||
                match->scene == SonicScene::Options))
                return match->scene;
            if (match->scene == SonicScene::Options) continue;
            if (match->scene == SonicScene::ZonePause) {
                zone_pause |= active;
                continue;
            }
            if (match->scene == SonicScene::ZoneMap) world_map_work = data;
            if (overlay_scene == SonicScene::Other) {
                overlay_scene = match->scene;
                overlay_work = data;
            }
        }
    }
    if (zone_pause) {
        if (scene_work) *scene_work = world_map_work;
        return SonicScene::ZonePause;
    }
    if (overlay_scene != SonicScene::Other) {
        if (scene_work) *scene_work = overlay_work;
        // The world map leaves dialogue tasks allocated while Sonic walks.
        // The guest enables its text and dialogue backing layers for the
        // duration of the conversation, including the space between pages.
        if (overlay_scene == SonicScene::ZoneMap &&
            (nds_gpu2d_read(0x04000000u, 4) & 0x0600u) == 0x0600u &&
            nds_gpu2d_read(0x0400000au, 2) == 0x4604u)
            return SonicScene::ZoneDialog;
        return overlay_scene;
    }
    if (special_scene != SonicScene::Other) return special_scene;
    if (boss_epilogue_work) {
        if (scene_work) *scene_work = boss_epilogue_work;
        // USA Extra epilogue owns 020486b9/02048731 until the final fade.
        // Credits delete this task, even though zone/act remain 8/2.
        if (act == 2 && bus_debug_read8(9, 0x022c457cu) == 8u) {
            if (extra_team_script && boss_epilogue_work &&
                sonic_arm9_word(boss_epilogue_work) == 0x02048635u) {
                if (scene_work) *scene_work = boss_epilogue_work;
                return SonicScene::ExtraTeamAttack;
            }
            return SonicScene::ExtraFinale;
        }
        return SonicScene::BossVictory;
    }
    // Extra Zone uses a different player task from the normal stage overlay.
    // Its two battle halves swap native LCD routing. Classify only the live
    // Extra controller so the single-screen presenter follows the actual
    // routed engine instead of retaining the preceding VS card as Other.
    if (act == 2 && bus_debug_read8(9, 0x022c457cu) == 8u) {
        const uint32_t work = sonic_arm9_word(0x0231f52cu);
        if (work >= 0x02000000u && work <= 0x023ff000u && !(work & 3u)) {
            const uint32_t task = sonic_arm9_word(work + 8u);
            constexpr uint32_t pool = 0x022b49a8u;
            if (task >= pool && task < pool + 256u * task_stride &&
                (task - pool) % task_stride == 0u) {
                const unsigned offset = task - pool;
                const auto extraUpdate = read_task_word(offset + 8u);
                if ((extraUpdate == 0x022ff008u || extraUpdate == 0x022fef68u) &&
                    !(read_task_word(offset + 0x14u) & 1u)) {
                    if (scene_work) *scene_work = work;
                    return extraUpdate == 0x022ff008u ? SonicScene::ExtraBattle : SonicScene::ExtraTransition;
                }
            }
        }
    }
    // No player and no stage intro yet: a live cutscene task is the
    // conversation itself, whatever the stale timer bit says. Without this it
    // was "Other", and the presenter kept the DS screen that only shows the
    // rotating logo until the fight began.
    if (!stage_intro && !player && boss_prologue_work) {
        if (scene_work) *scene_work = boss_prologue_work;
        return bus_debug_read8(9, 0x022c457cu) == 8u ? SonicScene::ExtraFinale : SonicScene::BossVictory;
    }
    if (!stage_intro && !player) return SonicScene::Other;
    // Regular zones use acts 0 and 1 for the "On Your Mark" intro.
    if (stage_intro) {
        if (act == 2) return SonicScene::BossEntry;
        if (act < 2 && bus_debug_read8(9, 0x022c457cu) < 7) return SonicScene::StageReady;
        return SonicScene::StageIntro;
    }
    if (act != 2) return SonicScene::Gameplay;
    // The defeat sequence stops the stage timer before the results task starts.
    return boss_timer_stopped && !stage_pause ? SonicScene::BossVictory : SonicScene::BossBattle;
}

// In the USA stage overlay, the same camera task tracks both LCDs and
// chooses between linked and independent views. In independent mode the
// game's own tile streamer, geometry and HUD use engine A's current camera.
struct SonicFrameView {
    int focus;
    bool player;
    bool stack_screens;
    bool horizontal_screens;
    bool boss_hud;
    bool pan_gameplay;
    bool boss_panel;
    int panel_lcd = -1;
    bool rings_panel = false;
    bool map_stats = false;
    bool menu_art = false;
    bool character_art = false;
    bool title_prompt = false;
    bool opening_art = false;
    bool stage_ready_art = false;
    bool special_intro_art = false;
    bool special_stage_play = false;
    bool special_stage_tap = false;
    bool native_options = false;
    bool title_backdrop = false;


    uint8_t foreground_layers() const {
        // OBJ plus BG1 for the Special Stage's scrolling instructions.
        return special_intro_art ? 0x12u : menu_art ? 0x10u : 0u;
    }

    unsigned visible_lcds() const {
        return focus < 0 || boss_hud ? 3u : 1u << focus;
    }
};

SonicFrameView sonic_frame_view(bool separate, bool menu_open, int main_lcd,
                               uint64_t now_ns, SonicScene& scene, uint32_t& scene_work) {
    scene_work = 0;
    scene = sonic_current_scene(&scene_work);
    // Both publisher logos are live on opposite LCDs during the native
    // splash task. Give the first one 2.5 seconds before switching LCDs.
    static bool was_splash = false;
    static uint64_t splash_start_ns = 0;
    if (scene == SonicScene::PublisherSplash && !was_splash)
        splash_start_ns = now_ns;
    was_splash = scene == SonicScene::PublisherSplash;
    const bool map_stats = scene == SonicScene::ZoneMap;
    const bool menu_art = scene == SonicScene::MainMenu || scene == SonicScene::CharacterSelect;
    const bool zone_dialog = scene == SonicScene::ZoneDialog;
    const bool selected = map_stats || menu_art || zone_dialog ||
        scene == SonicScene::ZoneActSelect || scene == SonicScene::Selection;
    const bool single_screen = !separate && g_sonic_pc.screen_mode;
    // A blanked engine has no published LCD, but POWCNT1 still routes it.
    // Keep focused scenes on that canvas throughout the display-mode switch.
    if (single_screen && main_lcd < 0)
        main_lcd = (nds_powercontrol9() & 0x8000u) ? 0 : 1;
    const bool compose_menu = single_screen && menu_art;
    const bool show_map_stats = single_screen && map_stats;
    const bool map_menu = zone_dialog || scene == SonicScene::ZonePause ||
        scene == SonicScene::ZoneActSelect;
    static uint64_t last_map_ns = 0;
    if (map_stats || map_menu) last_map_ns = now_ns;
    // During boss-act loading the old map LCD can remain selected.
    const bool entering_boss_act = scene == SonicScene::Other &&
        bus_debug_read8(9, 0x022c457du) == 2u;
    const bool map_exit = scene == SonicScene::Other && !entering_boss_act && last_map_ns &&
        now_ns - last_map_ns < 1'000'000'000ull;
    static uint64_t last_title_ns = 0;
    if (scene == SonicScene::TitleScreen) last_title_ns = now_ns;
    const bool title_exit = scene == SonicScene::Other && last_title_ns &&
        now_ns - last_title_ns < 1'000'000'000ull;
    const bool boot = title_exit || scene == SonicScene::PublisherSplash ||
        scene == SonicScene::OpeningAnimation || scene == SonicScene::TitleScreen;
    if (single_screen && boot) {
        constexpr uint64_t splash_logo_ns = 2'500'000'000ull;
        const int lcd = scene == SonicScene::OpeningAnimation ||
            (was_splash && now_ns - splash_start_ns >= splash_logo_ns) ? 1 : 0;
        SonicFrameView view{};
        view.focus = lcd;
        view.opening_art = scene == SonicScene::OpeningAnimation;
        view.menu_art = view.opening_art;
        view.title_prompt = scene == SonicScene::TitleScreen;
        view.title_backdrop = view.title_prompt || title_exit;
        return view;
    }
    static uint64_t last_boss_intro_ns = 0;
    static int last_boss_intro_lcd = 1;
    const bool boss_intro = scene == SonicScene::BossTransition || scene == SonicScene::BossEntry;
    const bool boss_loading = scene == SonicScene::Other && last_boss_intro_ns &&
        now_ns - last_boss_intro_ns < 1'500'000'000ull;
    if (single_screen && (boss_intro || boss_loading || scene == SonicScene::StageReady)) {
        SonicFrameView view{};
        view.focus = boss_loading ? last_boss_intro_lcd : main_lcd;
        if (scene == SonicScene::BossTransition && scene_work <= 0x023ff424u) {
            // The cutscene renders the two cameras in alternate frames.
            // The model's signed height crosses zero as it reaches the upper LCD.
            std::array<uint8_t, 4> height{};
            bus_debug_copy(9, scene_work + 0xbd8u, height.data(), height.size());
            view.focus = ((height[3] & 0x80u) != 0 ||
                (height[0] | height[1] | height[2] | height[3]) == 0) ? 1 : 0;
        }
        if (boss_intro) {
            last_boss_intro_ns = now_ns;
            last_boss_intro_lcd = view.focus;
        }
        view.stage_ready_art = scene == SonicScene::BossEntry || scene == SonicScene::StageReady;
        return view;
    }
    if (scene == SonicScene::Options) {
        SonicFrameView view{};
        view.focus = -1;
        view.native_options = true;
        view.horizontal_screens = true;
        return view;
    }
    static uint64_t last_special_scene_ns = 0;
    static int last_special_lcd = 1;
    const bool special_intro = scene == SonicScene::SpecialStageIntro;
    const bool special_play = scene == SonicScene::SpecialStagePlay &&
        !(bus_debug_read8(9, 0x022c4ef0u) & 1u);
    const bool special_emeralds = scene == SonicScene::SpecialStageEmeralds;
    if (special_intro || special_emeralds) {
        last_special_scene_ns = now_ns;
        // Engine B draws the wheel while Engine A draws the model.
        last_special_lcd = special_emeralds ? (main_lcd == 0 ? 1 : 0) : 1;
    } else if (scene != SonicScene::Other) {
        last_special_scene_ns = 0;
    }
    const bool special_loading = scene == SonicScene::Other && last_special_scene_ns &&
        now_ns - last_special_scene_ns < 1'500'000'000ull;
    if (single_screen && (special_intro || special_loading || special_play || special_emeralds)) {
        SonicFrameView view{};
        view.focus = special_play ? 1 : last_special_lcd;
        // After accepting touch, the DS draws the moving model through the
        // former prompt area. Use the full touch LCD for that animation.
        const bool show_prompt_layout = special_intro && scene_work >= 0x02000000u &&
            scene_work <= 0x023fffd0u && !(scene_work & 3u) &&
            static_cast<int32_t>(sonic_arm9_word(scene_work + 0x2cu)) <= 92;
        view.menu_art = show_prompt_layout;
        view.special_intro_art = show_prompt_layout;
        view.special_stage_play = special_play;
        return view;
    }
    if (compose_menu || show_map_stats || (single_screen && (map_menu || map_exit)))
        return {1, false, false, false, false, false, false,
                show_map_stats ? 0 : -1, false, show_map_stats, compose_menu,
                compose_menu && scene == SonicScene::CharacterSelect};
    const bool boss = scene == SonicScene::BossBattle;
    const bool player = boss || scene == SonicScene::BossVictory ||
        scene == SonicScene::Gameplay;
    const bool game_paused = (boss || scene == SonicScene::Gameplay) &&
        (bus_debug_read8(9, 0x022c4ef0u) & 1u) != 0;
    const bool force_dual = separate && (menu_open || game_paused);
    const bool boss_results = scene == SonicScene::Results &&
        bus_debug_read8(9, 0x022c457du) == 2;
    // Engine A draws the regular-act start prompt and results on its routed LCD.
    const int focus = single_screen ? main_lcd :
        sonic_pc_focus_screen(g_sonic_pc.screen_mode != 0, (player || boss_results) && !force_dual, main_lcd);
    return {
        focus,
        player,
        scene == SonicScene::BossTransition || (selected && !menu_open),
        false,
        separate && boss,
        scene == SonicScene::Gameplay && !game_paused,
        boss,
    };
}

int sonic_pc_focus_screen(bool enabled,bool player,int screen) {
    return enabled && player && (screen==0 || screen==1) ? screen : -1;
}