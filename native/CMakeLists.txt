cmake_minimum_required(VERSION 3.24)
project(kaido_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# SDL3 is static, so the exe needs no DLL next to it.
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)   # the renderer uses NVRHI
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

include(FetchContent)
find_package(SDL3 CONFIG QUIET)
if(NOT SDL3_FOUND)
    # Pinned tag, verified with: git ls-remote --tags https://github.com/libsdl-org/SDL release-3.4.12
    FetchContent_Declare(SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.12
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(SDL3)
endif()

if(TARGET SDL3::SDL3-static)
    set(KAIDO_SDL_TARGET SDL3::SDL3-static)
else()
    set(KAIDO_SDL_TARGET SDL3::SDL3)
endif()

# FFmpeg for the opening movie: the pinned LGPL shared build (native/tools/fetch_ffmpeg.ps1). Only avcodec,
# avutil and swscale are used. The GPL build is not used.
set(KAIDO_FFMPEG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../build/tools/ffmpeg/ffmpeg-n8.1.4-win64-lgpl-shared-8.1")
if(NOT EXISTS "${KAIDO_FFMPEG_DIR}/include/libavcodec/avcodec.h")
    message(FATAL_ERROR "FFmpeg not found in ${KAIDO_FFMPEG_DIR}. Run: powershell -NoProfile -File native\tools\fetch_ffmpeg.ps1")
endif()
set(KAIDO_FFMPEG_DLLS avcodec-62.dll avutil-60.dll swscale-9.dll swresample-6.dll)   # avcodec-62 imports swresample-6

# The renderer draws through NVRHI (Direct3D 12 and Vulkan), set up for Windows only.
if(NOT WIN32)
    message(FATAL_ERROR "The renderer is only set up for Windows")
endif()
set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_VALIDATION ON CACHE BOOL "" FORCE)
set(NVRHI_WITH_DX12 ON CACHE BOOL "" FORCE)
set(NVRHI_WITH_VULKAN ON CACHE BOOL "" FORCE)
# Pinned commit of https://github.com/NVIDIA-RTX/NVRHI (MIT; no release tags). It fetches the Vulkan and DirectX headers.
FetchContent_Declare(nvrhi
    GIT_REPOSITORY https://github.com/NVIDIA-RTX/NVRHI.git
    GIT_TAG 648f745142a929a1a61c91799a3be1f6969bbcf8)
FetchContent_MakeAvailable(nvrhi)

add_executable(kaido_native
    src/main.cpp
    src/platform/options.cpp
    src/vfs/folder_source.cpp
    src/vfs/iso_source.cpp
    src/vfs/game_source.cpp
    src/render/nvrhi/renderer_nvrhi.cpp
    src/render/nvrhi/device_d3d12.cpp
    src/render/nvrhi/device_vulkan.cpp
    src/render/present_common.cpp
    src/render/model_gpu.cpp
    src/formats/toc.cpp
    src/formats/save_data.cpp
    src/formats/save_writer.cpp
    src/formats/replay_file.cpp
    src/formats/key_map.cpp
    src/formats/nrv2e.cpp
    src/formats/tim2.cpp
    src/formats/model_pkg.cpp
    src/formats/car_db.cpp
    src/formats/car_parts.cpp
    src/formats/car_setup.cpp
    src/formats/cutting_sheet.cpp
    src/formats/plate.cpp
    src/formats/car_material.cpp
    src/formats/tyre_rewrite.cpp
    src/formats/model_selftest.cpp
    src/formats/pss.cpp
    src/formats/mpeg2_decoder.cpp
    src/platform/audio_out.cpp
    src/audio/spu_voice.cpp
    src/audio/bgm_stream.cpp
    src/audio/sound_bank.cpp
    src/audio/synth.cpp
    src/audio/sequence.cpp
    src/audio/reverb.cpp
    src/audio/car_sound.cpp
    src/audio/sound_system.cpp
    src/input/pad_state.cpp
    src/input/input_script.cpp
    src/input/live_input.cpp
    src/net/session.cpp
    src/net/session_selftest.cpp
    src/net/versus_link.cpp
    src/game/car_physics.cpp
    src/game/rival_ai.cpp
    src/game/battle.cpp
    src/game/box_contact.cpp
    src/game/ghost_run.cpp
    src/game/replay_camera.cpp
    src/game/car_tuning.cpp
    src/game/category.cpp
    src/game/gymkhana.cpp
    src/game/part_list.cpp
    src/game/part_change.cpp
    src/game/parts_shop.cpp
    src/game/dress_up.cpp
    src/game/drive_input.cpp
    src/game/race_smoke.cpp
    src/game/race_skid.cpp
    src/game/race_fx_params.cpp
    src/game/course_collision.cpp
    src/game/day_advance.cpp
    src/game/day_mail.cpp
    src/game/day_market.cpp
    src/game/day_rules.cpp
    src/game/day_tables.cpp
    src/game/dealer.cpp
    src/game/record_times.cpp
    src/game/record_tour.cpp
    src/game/new_game.cpp
    src/scenes/test_scene.cpp
    src/scenes/dev_garage3d_scene.cpp
    src/scenes/main_scene.cpp
    src/scenes/film_clip.cpp
    src/scenes/film_player.cpp
    src/scenes/movie_scene.cpp
    src/scenes/record_course.cpp
    src/scenes/record_state.cpp
    src/scenes/record_tour.cpp
    src/scenes/tour_art.cpp
    src/scenes/tour_state.cpp
    src/scenes/record_art.cpp
    src/scenes/record_scene.cpp
    src/scenes/vs_race.cpp
    src/scenes/net_panel.cpp
    src/scenes/vs_scene.cpp
    src/scenes/theater_state.cpp
    src/scenes/theater_art.cpp
    src/scenes/theater_scene.cpp
    src/scenes/replay_theater_state.cpp
    src/scenes/replay_theater_art.cpp
    src/scenes/replay_theater_scene.cpp
    src/scenes/option_state.cpp
    src/scenes/option_art.cpp
    src/scenes/option_scene.cpp
    src/scenes/setting_state.cpp
    src/scenes/setting_art.cpp
    src/scenes/rom_state.cpp
    src/scenes/rom_art.cpp
    src/scenes/parts_state.cpp
    src/scenes/parts_art.cpp
    src/scenes/parts_pages.cpp
    src/scenes/parts_preview.cpp
    src/scenes/parts_shop_state.cpp
    src/scenes/parts_shop_art.cpp
    src/scenes/dress_up_state.cpp
    src/scenes/dress_up_art.cpp
    src/scenes/body_color_state.cpp
    src/scenes/body_color_art.cpp
    src/scenes/sticker_tune_state.cpp
    src/scenes/sticker_tune_art.cpp
    src/scenes/sheet_preview.cpp
    src/scenes/doll_state.cpp
    src/scenes/doll_art.cpp
    src/scenes/shop_state.cpp
    src/scenes/shop_art.cpp
    src/scenes/day_shop_state.cpp
    src/scenes/day_shop_art.cpp
    src/scenes/used_dealer_state.cpp
    src/scenes/used_dealer_art.cpp
    src/scenes/tuning_dealer_state.cpp
    src/scenes/tuning_dealer_art.cpp
    src/scenes/day_result.cpp
    src/scenes/event_popup.cpp
    src/scenes/home_news.cpp
    src/scenes/name_entry.cpp
    src/scenes/plate_state.cpp
    src/scenes/plate_art.cpp
    src/scenes/boot_timeline.cpp
    src/scenes/boot_scene.cpp
    src/scenes/mode_select_scene.cpp
    src/scenes/mode_select_art.cpp
    src/scenes/mode_select_submenu.cpp
    src/scenes/home_art.cpp
    src/scenes/home_scene.cpp
    src/scenes/home_state.cpp
    src/scenes/garage_scene.cpp
    src/scenes/garage_state.cpp
    src/scenes/car_pages.cpp
    src/scenes/car_pages_art.cpp
    src/scenes/car_sheet_art.cpp
    src/scenes/car_select_art.cpp
    src/scenes/car_select_state.cpp
    src/scenes/garage_art.cpp
    src/scenes/info_screens.cpp
    src/scenes/info_text.cpp
    src/scenes/prize_info.cpp
    src/scenes/rival_info.cpp
    src/scenes/rival_battle.cpp
    src/scenes/sponsor_info.cpp
    src/scenes/tieup_sponsor.cpp
    src/scenes/prize_model.cpp
    src/scenes/course_info.cpp
    src/scenes/course_map.cpp
    src/scenes/tune_up_state.cpp
    src/scenes/tune_up_art.cpp
    src/scenes/test_run_state.cpp
    src/scenes/test_run_art.cpp
    src/scenes/parking_state.cpp
    src/scenes/battle_notice.cpp
    src/scenes/battle_reward.cpp
    src/scenes/parking_art.cpp
    src/scenes/practice.cpp
    src/scenes/category_state.cpp
    src/scenes/category_art.cpp
    src/scenes/garage3d.cpp
    src/scenes/race_cones.cpp
    src/scenes/race_course.cpp
    src/scenes/race_hud.cpp
    src/scenes/battle_hud.cpp
    src/scenes/tour_result.cpp
    src/scenes/tour_end.cpp
    src/scenes/replay_save.cpp
    src/scenes/race_scene.cpp
    src/scenes/env_layer_b.cpp
    src/scenes/load_scene.cpp
    src/ui/gs_memory.cpp
    src/ui/ui_resource.cpp
    src/ui/gs_draw.cpp
)
target_include_directories(kaido_native PRIVATE src "${KAIDO_FFMPEG_DIR}/include")
target_link_libraries(kaido_native PRIVATE ${KAIDO_SDL_TARGET}
    "${KAIDO_FFMPEG_DIR}/lib/avcodec.lib"
    "${KAIDO_FFMPEG_DIR}/lib/avutil.lib"
    "${KAIDO_FFMPEG_DIR}/lib/swscale.lib"
    nvrhi nvrhi_d3d12 nvrhi_vk Vulkan-Headers d3d12 dxgi dxguid)
foreach(dll IN LISTS KAIDO_FFMPEG_DLLS)
    add_custom_command(TARGET kaido_native POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${KAIDO_FFMPEG_DIR}/bin/${dll}" "$<TARGET_FILE_DIR:kaido_native>/${dll}")
endforeach()

if(MSVC)
    target_compile_options(kaido_native PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(kaido_native PRIVATE -Wall -Wextra)
endif()
