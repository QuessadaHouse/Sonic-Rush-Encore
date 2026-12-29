from pathlib import Path
runner=Path('build/recomp/host/nds/runner')
cmake=runner/'CMakeLists.txt'
s=cmake.read_text().replace('add_executable(nds_runner\n','add_library(nds_runner SHARED\n').replace('    src/runtime_exports.def','')
from host_network import configure as configure_network
cmake.write_text(configure_network(runner,s))
(runner/'Rush05Runner.cmake').write_text('target_link_libraries(nds_runner PRIVATE log android aaudio)\n')
with (runner/'Rush05Runner.cmake').open('a') as f:
    f.write('target_sources(nds_runner PRIVATE src/sonic_diag_log.cpp "'+Path("recomp/bridge.cpp").absolute().as_posix()+'")\n')
main=runner/'src/main.cpp'
s=main.read_text()
s=s.replace('debug_pump_start(port);','').replace('debug_pump_stop();','')
s=s.replace('interactive SDL mode','interactive Android mode').replace(
    'const int rc = nds_run_interactive_frontend(frontend_options);',
    'extern int android_frontend();\n        const int rc = android_frontend();')
assert 'android_frontend();' in s
# Respect the six language IDs of the original Nintendo DS cartridge.
# This is intentionally independent of the host's locale, and defaults to English.
legacy = 'const unsigned language = g_sonic_pc.game_language ? 5u : 1u;'
language = """const char* requested = std::getenv("RUSH_GAME_LANGUAGE");
        static constexpr const char* codes[] = {"ja", "en", "fr", "de", "it", "es"};
        static constexpr const char* names[] = {"Japanese", "English", "French", "German", "Italian", "Spanish"};
        unsigned language = 1;
        bool matched = !requested || !*requested;
        if (requested) {
            for (unsigned i = 0; i < 6; ++i) {
                if (std::strcmp(requested, codes[i]) == 0) {
                    language = i;
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) std::fprintf(stderr, "[firmware] Unrecognized RUSH_GAME_LANGUAGE; using English\\n");"""
old_log = 'language == 5u ? "Spanish" : "English"'
assert s.count(legacy) == 1 and s.count(old_log) == 1, "Pinned upstream language handling changed."
s = "#include <cstdlib>" + chr(10) + "#include <cstring>" + chr(10) + s.replace(legacy, language).replace(old_log, "names[language]")
main.write_text(s)
# Bind calls between generated banks and the runtime within the library.
with (runner/'Rush05Runner.cmake').open('a') as f:
    f.write('target_link_options(nds_runner PRIVATE "-Wl,--version-script='+Path("recomp/android.map").absolute().as_posix()+'")\n')
from effects import patch_effects
patch_effects(runner)
with (runner/'Rush05Runner.cmake').open('a') as f:
    f.write("""
target_compile_options(nds_runner PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-flto=thin;-g0>")
target_link_options(nds_runner PRIVATE "-Wl,--thinlto-cache-dir=${CMAKE_BINARY_DIR}/thin-cache")
""")
from compute import patch_compute
patch_compute(runner)

# Use the pinned USA task detector and LCD routing without SDL. Keep all
# camera and object-loader hooks untouched so game simulation stays native.
src = runner / "src"
video = (src / "sonic_pc_video.inc").read_text(encoding="utf8")
settings = (src / "sonic_pc_settings.cpp").read_text(encoding="utf8")
focus = settings.index("int sonic_pc_focus_screen(")
(src/"android_scene.inc").write_text(
    video[:video.index("class SonicContinuousCamera")]
    + video[video.index("struct SonicFrameView"):video.index("struct SonicLcdPrediction")]
    + video[video.index("SonicFrameView sonic_frame_view("):video.index("#if defined(NDS_HAVE_SDL3)")]
    + settings[focus:settings.index("\n}",focus)+2], encoding="utf8")
