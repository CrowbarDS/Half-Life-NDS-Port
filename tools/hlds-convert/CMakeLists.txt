cmake_minimum_required(VERSION 3.20)
project(hlds-convert LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

# A 32-bit Windows program may use 4 GB on a 64-bit Windows, not 2, if it says
# it can: maps are cooked several at once.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT MSVC)
    add_link_options(-Wl,--large-address-aware)
endif()

# ---------------------------------------------------------------------------
# meshoptimizer (thirdparty/meshoptimizer, MIT): the model meshes' thinning and
# strips. Only the parts of it the converter uses, as a library of its own --
# it is not ours to hold to our warnings. Floating-point contraction is off so
# that every machine thins a model to the same triangles.
# ---------------------------------------------------------------------------
add_library(meshoptimizer STATIC
    "${REPO_ROOT}/thirdparty/meshoptimizer/indexgenerator.cpp"
    "${REPO_ROOT}/thirdparty/meshoptimizer/rasterizer.cpp"
    "${REPO_ROOT}/thirdparty/meshoptimizer/simplifier.cpp"
    "${REPO_ROOT}/thirdparty/meshoptimizer/stripifier.cpp"
    "${REPO_ROOT}/thirdparty/meshoptimizer/vcacheoptimizer.cpp"
)
if(NOT MSVC)
    target_compile_options(meshoptimizer PRIVATE -ffp-contract=off)
endif()

# ---------------------------------------------------------------------------
# Core -- pure C++20, NO Qt.
#
# The GUI and the CLI are both thin drivers over this. Keeping Qt out is what
# lets the tests run fast and headless, and what lets a CI job without Qt still
# verify the conversion logic.
# ---------------------------------------------------------------------------
add_library(hlds_convert_core STATIC
    core/src/AtomicWrite.cpp
    core/src/BrushInfo.cpp
    core/src/BspFile.cpp
    core/src/Converter.cpp
    core/src/Cooker.cpp
    core/src/EntityCook.cpp
    core/src/EntityParser.cpp
    core/src/FaceBuilder.cpp
    core/src/GameIcon.cpp
    core/src/GxStream.cpp
    core/src/FarCells.cpp
    core/src/HeavyMaps.cpp
    core/src/StrictVis.cpp
    core/src/HeldPlaces.cpp
    core/src/LevelReport.cpp
    core/src/LevelWriter.cpp
    core/src/LightBake.cpp
    core/src/LightFit.cpp
    core/src/LightRefine.cpp
    core/src/DrawnLight.cpp
    core/src/SystemMemory.cpp
    core/src/Lz77.cpp
    core/src/MdlFile.cpp
    core/src/ModelCook.cpp
    core/src/ModelMesh.cpp
    core/src/ViewModelTrim.cpp
    core/src/NodGraph.cpp
    core/src/NpacWriter.cpp
    core/src/Inflate.cpp
    core/src/Pack.cpp
    core/src/PakFile.cpp
    core/src/Ps2Disc.cpp
    core/src/Ps2Map.cpp
    core/src/Ps2Model.cpp
    core/src/Ps2Picture.cpp
    core/src/MapStats.cpp
    core/src/MarkPieces.cpp
    core/src/Materials.cpp
    core/src/MeshOptimize.cpp
    core/src/NumberText.cpp
    core/src/PathNodes.cpp
    core/src/Portals.cpp
    core/src/SoundCook.cpp
    core/src/SpriteCook.cpp
    core/src/TextureEncoder.cpp
    core/src/TitlesFile.cpp
    core/src/AviFile.cpp
    core/src/UiCook.cpp
    core/src/HudScript.cpp
    core/src/TextureBudget.cpp
    core/src/TextureFamily.cpp
    core/src/PaletteStudy.cpp
    core/src/AtlasStudy.cpp
    core/src/ModelAtlas.cpp
    core/src/TextureCook.cpp
    core/src/TextureImage.cpp
    core/src/TextureSize.cpp
    core/src/TextureVariants.cpp
    core/src/WadFile.cpp
    core/src/WaterGrid.cpp
    core/src/WorkPlan.cpp
)

# The version, from `git describe`: the same one the ROM gets (tools/buildid.py).
# Run at every build; the file only changes when the version does.
set(HLDS_VERSION_FILE "${CMAKE_CURRENT_BINARY_DIR}/generated/Version.gen.cpp")
add_custom_target(hlds_version
    COMMAND ${CMAKE_COMMAND} -DROOT=${REPO_ROOT} -DOUT=${HLDS_VERSION_FILE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.cmake
    BYPRODUCTS ${HLDS_VERSION_FILE})
target_sources(hlds_convert_core PRIVATE ${HLDS_VERSION_FILE})
add_dependencies(hlds_convert_core hlds_version)

target_include_directories(hlds_convert_core PUBLIC
    core/include
    "${REPO_ROOT}/shared"      # the formats the DS also compiles
    "${REPO_ROOT}/thirdparty"  # <yas/...>, same spelling as the ARM9 build
)

find_package(Threads REQUIRED)
target_link_libraries(hlds_convert_core PUBLIC Threads::Threads PRIVATE meshoptimizer)

# yas reads its byte order from these, exactly as the ARM9 build pins it
# (build.py): both sides must be told the same thing, explicitly.
target_compile_definitions(hlds_convert_core PUBLIC _LITTLE_ENDIAN)

if(NOT MSVC)
    target_compile_options(hlds_convert_core PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# Tests
#
# No Valve data is in this repository and none may be added, so every test
# here runs on a level built in memory (tests/TestBspBuilder.hpp). Tests that
# want real maps read HLDS_VALVE_DIR from the environment and leave those checks
# out without it; one that then has nothing left to check returns 77: skipped.
# ---------------------------------------------------------------------------
# The installer's decisions: no Qt either, and tested with the rest.
add_library(hlds_install STATIC install/Install.cpp install/BoxArt.cpp install/CardState.cpp install/DiscImage.cpp install/MapNames.cpp
    install/Release.cpp install/RomHeader.cpp install/SaveBackup.cpp)
target_include_directories(hlds_install PUBLIC install
    PRIVATE "${REPO_ROOT}/shared" # (HlGame.hpp: which games, in which folders)
    "${REPO_ROOT}/thirdparty") # (stb/stb_image.h: Steam's covers are JPEG files)
target_compile_features(hlds_install PUBLIC cxx_std_20)
# (What unpacks the PlayStation 2 disc is the converter's: Ps2Disc.hpp.)
target_link_libraries(hlds_install PUBLIC hlds_convert_core)

# The console's programs, built into the converter: a release's converter is
# given the ROMs made with it -- one a game: Half-Life's, Blue Shift's,
# Opposing Force's, They Hunger's, Decay's -- and puts each on the card when
# the card has its game's data and none, or another. Empty (a build for working on the converter):
# none is built in, and the window looks for them beside it. (One source a
# program: all in one would strain the compiler's memory.)
set(HLDS_BUNDLED_ROM "" CACHE FILEPATH "Half-Life's console program to build into the converter (empty: none)")
set(HLDS_BUNDLED_ROM_BSHIFT "" CACHE FILEPATH "Blue Shift's console program to build into the converter (empty: none)")
set(HLDS_BUNDLED_ROM_GEARBOX "" CACHE FILEPATH "Opposing Force's console program to build into the converter (empty: none)")
set(HLDS_BUNDLED_ROM_HUNGER "" CACHE FILEPATH "They Hunger's console program to build into the converter (empty: none)")
set(HLDS_BUNDLED_ROM_DECAY "" CACHE FILEPATH "Decay's console program to build into the converter (empty: none)")
add_executable(hlds-embed-rom cmake/EmbedRom.cpp)
set(hlds_rom_sources "")
set(hlds_rom_game 0)
foreach(hlds_rom_var HLDS_BUNDLED_ROM HLDS_BUNDLED_ROM_BSHIFT HLDS_BUNDLED_ROM_GEARBOX HLDS_BUNDLED_ROM_HUNGER
        HLDS_BUNDLED_ROM_DECAY)
    set(hlds_rom_file "${CMAKE_CURRENT_BINARY_DIR}/generated/BundledRom${hlds_rom_game}.gen.cpp")
    if(${hlds_rom_var})
        if(NOT EXISTS "${${hlds_rom_var}}")
            message(FATAL_ERROR "${hlds_rom_var}: ${${hlds_rom_var}} not found")
        endif()
        message(STATUS "hlds-convert: a console program built in, from ${${hlds_rom_var}}")
        set(hlds_rom_input "${${hlds_rom_var}}")
        set(hlds_rom_depends "${${hlds_rom_var}}")
    else()
        set(hlds_rom_input "-")
        set(hlds_rom_depends "")
    endif()
    add_custom_command(OUTPUT ${hlds_rom_file}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
        COMMAND hlds-embed-rom "${hlds_rom_input}" ${hlds_rom_file} bundledRom${hlds_rom_game}
        DEPENDS hlds-embed-rom ${hlds_rom_depends}
        VERBATIM)
    list(APPEND hlds_rom_sources ${hlds_rom_file})
    math(EXPR hlds_rom_game "${hlds_rom_game} + 1")
endforeach()
add_library(hlds_bundled_rom STATIC ${hlds_rom_sources})
target_link_libraries(hlds_bundled_rom PUBLIC hlds_install)

# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
add_executable(hlds-convert cli/main.cpp)
target_link_libraries(hlds-convert PRIVATE hlds_convert_core hlds_bundled_rom)

option(HLDS_BUILD_TESTS "Build the converter tests" ON)
if(HLDS_BUILD_TESTS)
    enable_testing()
    # The suites are built unoptimised: the game is header-only (shared/), so
    # each suite compiles all of it again, and optimising that took five times
    # as long (test_monsters: 220 s against 40 s) for runs that are short
    # either way. The converter itself stays optimised.
    set(HLDS_TEST_OPTIMISE $<IF:$<CXX_COMPILER_ID:MSVC>,/Od,-O0>)
    add_executable(test_install tests/test_install.cpp)
    target_compile_options(test_install PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(test_install PRIVATE hlds_install)
    target_include_directories(test_install PRIVATE "${REPO_ROOT}/shared") # (HlIcon.hpp)
    add_test(NAME test_install COMMAND test_install)
    # What the hub decides: a card's state, its saves kept, the versions.
    add_executable(test_hub tests/test_hub.cpp)
    target_compile_options(test_hub PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(test_hub PRIVATE hlds_install)
    target_include_directories(test_hub PRIVATE "${REPO_ROOT}/shared")
    add_test(NAME test_hub COMMAND test_hub)
    # The game on a disc image; and, where a tool that makes them is found, an
    # image of that tool's read too.
    add_executable(test_disc tests/test_disc.cpp)
    target_compile_options(test_disc PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(test_disc PRIVATE hlds_install hlds_convert_core)
    add_test(NAME test_disc COMMAND test_disc)
    find_program(HLDS_ISO_TOOL NAMES xorriso genisoimage mkisofs)
    if(HLDS_ISO_TOOL)
        add_test(NAME disc_tool COMMAND test_disc --with-tool ${HLDS_ISO_TOOL})
    endif()
    foreach(test_name
            test_anim
            test_atlas
            test_chrome
            test_skinset
            test_brush
            test_bsp
            test_cook
            test_entities
            test_geometry
            test_level
            test_logic
            test_ladders
            test_track
            test_monsters
            test_ai
            test_talk
            test_soldiers
            test_ui
            test_hud
            test_lod
            test_titles
            test_locale
            test_view
            test_icon
            test_drawplan
            test_controls
            test_commands
            test_lineedit
            test_rumble
            test_avi
            test_net
            test_netmaps
            test_wifislots
            test_netnext
            test_netquiet
            test_netjoin
            test_demo
            test_dlcache
            test_dlsend
            test_airfetch
            test_people
            test_boxes
            test_families
            test_incident
            test_blastpit
            test_powerup
            test_arrivals
            test_mixer
            test_roomdsp
            test_audiolink
            test_voice
            test_stereomusic
            test_musicfill
            test_loadslots
            test_dsproom
            test_cascade
            test_uplink
            test_actors
            test_softdiv
            test_softroot
            test_lengthcmp
            test_sound
            test_sprite
            test_markpieces
            test_effects
            test_manifest
            test_cardmodes
            test_npac
            test_writes
            test_graph
            test_pack
            test_mdl
            test_viewmodel
            test_mesh
            test_drawnlight
            test_movers
            test_physics
            test_dsp
            test_divfree
            test_game_families
            test_save
            test_savefiles
            test_savestate
            test_texture
            test_texturestream
            test_wad
            test_aliens
            test_military
            test_tanks
            test_bosses
            test_xen
            test_portals
            test_heavymaps
            test_gxbounds
            test_brushplan
            test_heldplaces
            test_round39
            test_revisit
            test_skill
            test_achievements
            test_decay
            test_coop
            test_solo
            test_games
            test_pak
            test_ps2
            test_ps2rules
            test_netbody
            test_workplan
            test_aimmarks)
        add_executable(${test_name} tests/${test_name}.cpp)
        target_compile_options(${test_name} PRIVATE ${HLDS_TEST_OPTIMISE})
        target_link_libraries(${test_name} PRIVATE hlds_convert_core)
        add_test(NAME ${test_name} COMMAND ${test_name})
        # (A suite with nothing to check without the game says so with this.)
        set_tests_properties(${test_name} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()

    # Decay's missions, each played from start to end: a test each, to run
    # side by side; always optimised, as they look for ways all over a map.
    add_executable(test_missions tests/test_missions.cpp)
    target_compile_options(test_missions PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/O2,-O2>)
    target_link_libraries(test_missions PRIVATE hlds_convert_core)
    foreach(hlds_mission accident1 accident2 hazard uplink dampen dorms signal focus lasers fubar alien)
        add_test(NAME test_mission_${hlds_mission} COMMAND test_missions)
        set_tests_properties(test_mission_${hlds_mission} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3000
                             ENVIRONMENT "HLDS_MISSION=dy_${hlds_mission}")
        # (... and by one, who changes over between the two.)
        add_test(NAME test_solomission_${hlds_mission} COMMAND test_missions)
        set_tests_properties(test_solomission_${hlds_mission} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3000
                             ENVIRONMENT "HLDS_MISSION=dy_${hlds_mission};HLDS_PLAY_SOLO=1")
    endforeach()

    # The shared code as each game's console program compiles it (HLDS_GAME:
    # shared/HlGameBuild.hpp), and as the converter does: no converter linked
    # in (its inline functions are the converter's way). Each writes a save
    # and settings, which must be the same bytes as the converter's way's.
    foreach(hlds_flag_game hl shift opfor hunger decay all)
        add_executable(test_gameflags_${hlds_flag_game} tests/test_gameflags.cpp)
        target_include_directories(test_gameflags_${hlds_flag_game} PRIVATE "${REPO_ROOT}/shared" "${REPO_ROOT}/thirdparty")
        target_compile_definitions(test_gameflags_${hlds_flag_game} PRIVATE _LITTLE_ENDIAN)
        target_compile_features(test_gameflags_${hlds_flag_game} PRIVATE cxx_std_20)
        add_test(NAME test_gameflags_${hlds_flag_game}
                 COMMAND test_gameflags_${hlds_flag_game} ${CMAKE_CURRENT_BINARY_DIR}/gameflags_${hlds_flag_game}.bin)
        set_tests_properties(test_gameflags_${hlds_flag_game} PROPERTIES FIXTURES_SETUP gameflags)
    endforeach()
    target_compile_definitions(test_gameflags_hl PRIVATE HLDS_GAME=0)
    target_compile_definitions(test_gameflags_shift PRIVATE HLDS_GAME=1)
    target_compile_definitions(test_gameflags_opfor PRIVATE HLDS_GAME=2)
    target_compile_definitions(test_gameflags_hunger PRIVATE HLDS_GAME=3)
    target_compile_definitions(test_gameflags_decay PRIVATE HLDS_GAME=4)
    foreach(hlds_flag_game hl shift opfor hunger decay)
        add_test(NAME test_gameflags_same_${hlds_flag_game}
                 COMMAND ${CMAKE_COMMAND} -E compare_files ${CMAKE_CURRENT_BINARY_DIR}/gameflags_all.bin
                         ${CMAKE_CURRENT_BINARY_DIR}/gameflags_${hlds_flag_game}.bin)
        set_tests_properties(test_gameflags_same_${hlds_flag_game} PROPERTIES FIXTURES_REQUIRED gameflags)
    endforeach()

    # The console's own code that puts a map sent to it together on its card
    # (the ROM's source, over stand-ins: tests/console/). Where the C library
    # has what the console's has of files and folders.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(test_mapshare tests/test_mapshare.cpp)
        target_include_directories(test_mapshare BEFORE PRIVATE tests/console "${REPO_ROOT}/source")
        target_link_libraries(test_mapshare PRIVATE hlds_convert_core)
        add_test(NAME test_mapshare COMMAND test_mapshare)
    endif()

    # Not a suite: the port's side of tools/ref/diag.sh, a scenario played
    # through the game's code and logged as the real game's diagnostic build
    # logs it.
    add_executable(diag_replay tests/diag_replay.cpp)
    target_compile_options(diag_replay PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(diag_replay PRIVATE hlds_convert_core)

    # Not a suite either: how well each face of a map is lit by the light
    # its corners carry, against the map's own lightmap (light_audit.cpp).
    add_executable(light_audit tests/light_audit.cpp)
    target_compile_options(light_audit PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(light_audit PRIVATE hlds_convert_core)
    # Where the lamp's light can crack or fight on a map (lamp_audit.cpp).
    add_executable(lamp_audit tests/lamp_audit.cpp)
    target_compile_options(lamp_audit PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(lamp_audit PRIVATE hlds_convert_core)
    # What a map's world textures would gain from more colours, were their
    # palettes one pool (palette_study.cpp).
    add_executable(palette_study tests/palette_study.cpp)
    target_compile_options(palette_study PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(palette_study PRIVATE hlds_convert_core)
    # How a model's skin atlas could be laid out to keep more of what is
    # seen (atlas_study.cpp).
    add_executable(atlas_study tests/atlas_study.cpp)
    target_compile_options(atlas_study PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(atlas_study PRIVATE hlds_convert_core)

    # Why a person's clothes look soft (texture and skin study): each skin made
    # as the cook makes it, every texture measured. A measure, not a suite.
    add_executable(skin_study tests/skin_study.cpp)
    target_compile_options(skin_study PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(skin_study PRIVATE hlds_convert_core)
    add_executable(ptex_study tests/ptex_study.cpp)
    target_compile_options(ptex_study PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(ptex_study PRIVATE hlds_convert_core)
    add_executable(sharp_survey tests/sharp_survey.cpp)
    target_compile_options(sharp_survey PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(sharp_survey PRIVATE hlds_convert_core)
    add_executable(sprite_trim tests/sprite_trim.cpp)
    target_compile_options(sprite_trim PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(sprite_trim PRIVATE hlds_convert_core)
    # ... and what other ways of laying a skin out give each map.
    add_executable(skin_maps tests/skin_maps.cpp)
    target_compile_options(skin_maps PRIVATE ${HLDS_TEST_OPTIMISE})
    target_link_libraries(skin_maps PRIVATE hlds_convert_core)

    # The DSi's DSP program (teak/, assembly) run in an emulated DSP and held
    # against its model, sample for sample (tools/dspsim). Skipped where the
    # emulator or the Teak toolchain is not there: the script says which.
    add_test(NAME dspsim COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/../dspsim/run.sh)
    set_tests_properties(dspsim PROPERTIES SKIP_RETURN_CODE 2 ENVIRONMENT "DSPSIM_BUDGET=25")

    # The game's families as the ROM carries them, held to loading as
    # dsltool's do (tools/dsl_strip.py, tools/dsl_family.py), and the
    # program's ID they are tied to (tools/program_id.py): on made-up ones.
    # (Python is the ROM build's; a system that builds only the converter may
    # have none, and then these are left out.)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME dsl_strip_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../dsl_strip.py --self-test)
        # The Linux packages' versions, made from the converter's own.
        add_test(NAME pkgversion_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../package/pkgversion.py --self-test)
        add_test(NAME dsl_family_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../dsl_family.py --self-test)
        add_test(NAME program_id_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../program_id.py --self-test)
        add_test(NAME ovl_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../ovl.py --self-test)
        add_test(NAME uitext_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../uitext.py --self-test)
        add_test(NAME uitext_check_self COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../uitext_check.py --self-test)
    else()
        message(STATUS "Python 3 not found: the dsl_strip tests are left out")
    endif()

    # Not a test: writes a synthetic map with one brush of each kind in front
    # of the player, for looking at on the console (tests/make_test_map.cpp).
    add_executable(hlds-testmap tests/make_test_map.cpp)
    target_link_libraries(hlds-testmap PRIVATE hlds_convert_core)
endif()

# ---------------------------------------------------------------------------
# GUI -- Qt Widgets, optional.
#
# A thin driver over the core, for players who would rather pick two folders
# than type a command. Left out, with a note, when Qt is not installed: the
# CLI converts exactly the same files. Qt 6 where there is one; Qt 5.15 for
# the systems Qt 6 has left behind (32-bit Windows).
# ---------------------------------------------------------------------------
option(HLDS_BUILD_GUI "Build the Qt converter GUI" ON)
option(HLDS_QT5 "Build the GUI with Qt 5.15, not Qt 6" OFF)
if(HLDS_BUILD_GUI)
    if(NOT HLDS_QT5)
        find_package(Qt6 6.8 QUIET COMPONENTS Network Widgets)
    endif()
    if(Qt6_FOUND)
        set(HLDS_QT 6)
    else()
        find_package(Qt5 5.15 QUIET COMPONENTS Network Widgets)
        if(Qt5_FOUND)
            set(HLDS_QT 5)
        endif()
    endif()
    if(HLDS_QT)
        message(STATUS "hlds-convert-gui: Qt ${HLDS_QT}")
        add_subdirectory(gui)
    else()
        message(STATUS "Qt 6.8+ or 5.15 Widgets not found: hlds-convert-gui will not be built")
    endif()
endif()
