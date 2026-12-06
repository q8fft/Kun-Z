# Kun-Z - NESRecomp cycle-backend game project.
# Mirrors third_party/nesrecomp/runner/cyc/project/CMakeLists.txt but declares
# C and CXX (the runtime has C++ units). The NESRecomp checkout stays unchanged.
# Your own copy of the game is needed to build (BUILDING.md); nothing of it is stored in this repository.
cmake_minimum_required(VERSION 3.20)
project(NekketsuSoccerRecomp C CXX)

set(NESRECOMP_ROM "${CMAKE_CURRENT_LIST_DIR}/../original/nekketsu_soccer_j.nes" CACHE FILEPATH "Your own copy of the game (.nes); see BUILDING.md")
if(NOT EXISTS "${NESRECOMP_ROM}")
    message(FATAL_ERROR "Put your own copy of the game at original/nekketsu_soccer_j.nes or set NESRECOMP_ROM (BUILDING.md)")
endif()
set(NESRECOMP_GAME_CONFIG "${CMAKE_CURRENT_LIST_DIR}/game.toml" CACHE FILEPATH "game.toml")
set(NESRECOMP_CYCLE_SEEDS "" CACHE FILEPATH "Cycle seed file (optional)")
set(NESRECOMP_HOST_COMPILER "" CACHE FILEPATH "Prebuilt host NESRecomp (optional)")
set(NESRECOMP_GAME_ID "nekketsu-soccer" CACHE STRING "Id mod manifests target" FORCE)
option(NESRECOMP_HEADLESS "Build without SDL window/audio support" OFF)
option(KUNZ_RELEASE "Build the program that is given away: without the game, and its launcher (release/)" OFF)

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/cycle_seeds.txt" AND NOT NESRECOMP_CYCLE_SEEDS)
    set(NESRECOMP_CYCLE_SEEDS "${CMAKE_CURRENT_LIST_DIR}/cycle_seeds.txt")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../third_party/nesrecomp/runner/cyc/project.cmake")

set(options "")
if(NESRECOMP_HEADLESS)
    list(APPEND options HEADLESS)
endif()
nesrecomp_add_cycle_game(nes_game ROM "${NESRECOMP_ROM}"
    GAME_CONFIG "${NESRECOMP_GAME_CONFIG}" SEED_FILE "${NESRECOMP_CYCLE_SEEDS}"
    RECOMPILER "${NESRECOMP_HOST_COMPILER}" ${options}
    HOST_EXTRAS
        "${CMAKE_CURRENT_LIST_DIR}/extras/extras.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/nmi_probe.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/autopilot.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/registry.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/team_select.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/team_match.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/team_play.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/team_art.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/abilities.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/pace.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/overlay.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/moves.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/techniques.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/setup.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/studio.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/league.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/progress.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/scenes.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/storms.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/names.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/shot_lab.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/stadium_art.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/length_glue.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/engine_glue.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/tour_glue.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/story_record.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/audio_glue.c"
        "${CMAKE_CURRENT_LIST_DIR}/extras/recordings.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/content.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/files.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/ai_decide.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/ai_profile.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/rules.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/shots.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/moves.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/kicks.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/techniques.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/tactics.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/ground.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/contact.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/motion.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/league.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/zones.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/field.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/goal.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/length.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/ball.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/sound.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/music.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/tune.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/scene.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/weather.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/shootout.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/crowd.c"
        "${CMAKE_CURRENT_LIST_DIR}/../engine/tournament.c")
target_include_directories(nes_game PRIVATE "${CMAKE_CURRENT_LIST_DIR}/extras"
    "${CMAKE_CURRENT_LIST_DIR}/../engine"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/nesrecomp/runner/include")
if(NOT NESRECOMP_HEADLESS)
    target_compile_definitions(nes_game PRIVATE KUNZ_WINDOWED)
endif()

if(MSVC)
    target_sources(nes_game PRIVATE "${CMAKE_CURRENT_LIST_DIR}/utf8.manifest")
endif()

if(KUNZ_RELEASE)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    set(facts "${CMAKE_CURRENT_BINARY_DIR}/release")
    get_target_property(all nes_game SOURCES)
    set(game ${all})
    list(FILTER game INCLUDE REGEX "/generated/")
    list(FILTER all EXCLUDE REGEX "/generated/")
    list(GET game 0 first)
    get_filename_component(generated "${first}" DIRECTORY)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/../tools/release/facts.py" "${generated}" "${facts}"
        COMMAND_ERROR_IS_FATAL ANY)
    set_property(TARGET nes_game PROPERTY SOURCES ${all} "${CMAKE_CURRENT_LIST_DIR}/release/native.c")
    target_include_directories(nes_game PRIVATE "${facts}")
    target_link_options(nes_game PRIVATE /SUBSYSTEM:CONSOLE)
    add_executable(Kun-Z WIN32 "${CMAKE_CURRENT_LIST_DIR}/release/launcher.c")
    target_include_directories(Kun-Z PRIVATE "${facts}")
    target_compile_options(Kun-Z PRIVATE /utf-8 /D_CRT_SECURE_NO_WARNINGS)
    set_property(TARGET Kun-Z PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    target_link_libraries(Kun-Z PRIVATE comdlg32 bcrypt user32)
endif()

# TEMPORARY: MSVC 19.43 (VS 17.13, toolset 14.43)
# hits internal compiler error C1001 in hw_apu.c line 1757 (voice_leave struct
# copies) at /O1 and /O2; /Od compiles. Remove once the toolchain is VS 17.14+
# or the engine is built with clang.
if(MSVC AND CMAKE_C_COMPILER_VERSION VERSION_LESS 19.44)
    set_source_files_properties(
        "${CMAKE_CURRENT_LIST_DIR}/../third_party/nesrecomp/runner/cyc/hw_apu.c"
        TARGET_DIRECTORY nes_game PROPERTIES COMPILE_OPTIONS "/Od")
endif()
