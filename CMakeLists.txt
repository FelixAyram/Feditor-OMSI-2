cmake_minimum_required(VERSION 3.24)
project(omsi-f4-engine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OMSI_BUILD_VULKAN "Build Vulkan backend" OFF)
set(OMSI_ULTRALIGHT_ROOT "" CACHE PATH "Ultralight SDK root (include/lib/bin)")

find_package(glfw3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

add_library(omsi_core
    src/core/logger.cpp
    src/platform/win32_shell_open.cpp
    src/core/http_client.cpp
    src/core/options_loader.cpp
    src/cfg/cfg_parser.cpp
    src/cfg/game_text.cpp
    src/o3d/o3d_loader.cpp
    src/o3d/o3d_writer.cpp
    src/map/omsi_map_loader.cpp
    src/beamng/bng_json.cpp
    src/beamng/bng_vfs.cpp
    src/beamng/bng_level.cpp
    src/beamng/bng_dae.cpp
    src/beamng/bng_assets.cpp
    src/beamng/bng_session.cpp
    src/beamng/bng_prefab.cpp
    src/beamng/bng_torque.cpp
    src/beamng/bng_roads.cpp
    src/map/map_attachment.cpp
    src/map/map_tile_layout.cpp
    src/map/map_tile_editor.cpp
    src/map/map_geo_tools.cpp
    src/map/dem_geotiff.cpp
    src/map/editor_map_workspace.cpp
    src/map/map_restore_points.cpp
    src/map/map_tiles_delete.cpp
    src/map/map_create.cpp
    src/map/map_elsewhere.cpp
    src/map/map_merge.cpp
    src/ets2/archive.cpp
    src/ets2/attached.cpp
    src/ets2/cityhash.cpp
    src/ets2/export.cpp
    src/ets2/goods.cpp
    src/ets2/import.cpp
    src/ets2/model.cpp
    src/ets2/omsi_io.cpp
    src/ets2/open.cpp
    src/ets2/picture.cpp
    src/ets2/sector.cpp
    src/ets2/sii.cpp
    src/ets2/things.cpp
    src/proton/files.cpp
    src/proton/export.cpp
    src/proton/import.cpp
    src/proton/bus_import.cpp
    src/proton/bus_export.cpp
    src/proton/bus_zip.cpp
    src/beamng_convert/common.cpp
    src/beamng_convert/omsi_side.cpp
    src/beamng_convert/signals.cpp
    src/beamng_convert/cdae.cpp
    src/beamng_convert/import.cpp
    src/beamng_convert/export.cpp
    src/routegen/osm_data.cpp
    src/routegen/netex_import.cpp
    src/routegen/local_region.cpp
    src/routegen/graph.cpp
    src/routegen/rail_decks.cpp
    src/routegen/bents.cpp
    src/routegen/match_shape.cpp
    src/routegen/own_line.cpp
    src/routegen/smooth.cpp
    src/routegen/levels.cpp
    src/routegen/lane_check.cpp
    src/routegen/line_follow.cpp
    src/routegen/open_sides.cpp
    src/routegen/even_lanes.cpp
    src/routegen/turns.cpp
    src/routegen/aerial_cross.cpp
    src/routegen/crossing_fit.cpp
    src/routegen/crossing_read.cpp
    src/routegen/cross_case.cpp
    src/routegen/art.cpp
    src/routegen/ground_art.cpp
    src/routegen/signs.cpp
    src/routegen/metro_art.cpp
    src/routegen/route_signs.cpp
    src/routegen/signal_looks.cpp
    src/routegen/signal_models.cpp
    src/routegen/lamp_looks.cpp
    src/routegen/lamp_models.cpp
    src/routegen/name_plates.cpp
    src/routegen/foot_sheet.cpp
    src/routegen/crossing_gear.cpp
    src/routegen/footways.cpp
    src/routegen/stop_looks.cpp
    src/routegen/stop_models.cpp
    src/routegen/corner_things.cpp
    src/routegen/corner_shapes.cpp
    src/routegen/fronts.cpp
    src/routegen/tall_fronts.cpp
    src/routegen/shop_fronts.cpp
    src/routegen/footprints.cpp
    src/routegen/place_data.cpp
    src/routegen/city_models.cpp
    src/routegen/webp_lossless.cpp
    src/routegen/spline_pack.cpp
    src/routegen/hong_kong.cpp
    src/routegen/stop_bays.cpp
    src/routegen/bus_bays.cpp
    src/routegen/house_shapes.cpp
    src/routegen/massing.cpp
    src/routegen/volumes.cpp
    src/routegen/rooftop.cpp
    src/routegen/city_look.cpp
    src/routegen/decor_shapes.cpp
    src/routegen/forest_shape.cpp
    src/routegen/edges.cpp
    src/routegen/edges_sheet.cpp
    src/routegen/places.cpp
    src/routegen/station_shapes.cpp
    src/routegen/station_models.cpp
    src/routegen/fuel_station.cpp
    src/routegen/street_look.cpp
    src/routegen/ai_source.cpp
    src/routegen/object_lists.cpp
    src/routegen/omsi_textures.cpp
    src/routegen/route_edits.cpp
    src/routegen/gen_speed.cpp
    src/routegen/route_preview.cpp
    src/routegen/route_map_gen.cpp
    src/material/pbr_maps.cpp
    src/ui/pbr_window.cpp
    src/editor/sco_texture_tools.cpp
    src/editor/sco_texture_bake.cpp
    src/ui/sco_texture_window.cpp
    src/ui/assistant_window.cpp
    src/ui/ai_link_panel.cpp
    src/editor/map_assistant.cpp
    src/editor/own_building.cpp
    src/editor/vehicle_tune.cpp
    src/editor/assistant_places.cpp
    src/ui/own_object_window.cpp
    src/tt/tt_loader.cpp
    src/tt/tt_man.cpp
    src/tt/duty_view.cpp
    src/tt/trip_planner.cpp
    src/editor/house_gen.cpp
    src/editor/house_save.cpp
    src/tt/tt_hof.cpp
    src/tt/tt_editor_ui.cpp
    src/sco/sco_loader.cpp
    src/sco/oft_font.cpp
    src/sco/crossing_height_deform.cpp
    src/x/x_mesh_loader.cpp
    src/model/model_cfg_loader.cpp
    src/model/visible_runtime.cpp
    src/model/mesh_animator.cpp
    src/script/var_registry.cpp
    src/script/constfile_loader.cpp
    src/script/osc_runtime.cpp
    src/script/osc_vm.cpp
    src/script/map_scenery_script.cpp
    src/script/vehicle_state_logger.cpp
    src/script/vehicle_runtime.cpp
    src/sound/sound_runtime.cpp
    src/sound/editor_sfx.cpp
    src/sound/miniaudio_impl.cpp
    src/sound/app_session_volume.cpp
    src/sound/world_sound.cpp
    src/sound/world_sound_cfg.cpp
    src/sound/world_sound_scene.cpp
    src/ui/world_sound_window.cpp
    src/test/vehicle_test_runner.cpp
    src/vehicle/bus_loader.cpp
    src/vehicle/bus_catalog.cpp
    src/vehicle/cabin_paths_loader.cpp
    src/vehicle/cti_loader.cpp
    src/vehicle/bus_body_physics.cpp
    src/vehicle/collision.cpp
    src/vehicle/wheel_detect.cpp
    src/input/vehicle_input_bindings.cpp
    src/spline/sli_loader.cpp
    src/spline/sli_writer.cpp
    src/spline/spline_geometry.cpp
    src/world/world_loader.cpp
    src/world/world_load_job.cpp
    src/world/world_height.cpp
    src/input/fly_camera.cpp
    src/input/editor_camera.cpp
    src/input/orbit_camera.cpp
    src/input/luna_camera.cpp
    src/input/omsi_bus_camera.cpp
    src/input/omsi_inputs_loader.cpp
    src/input/omsi_view_input_bindings.cpp
    src/editor/editor_sli_bake.cpp
    src/editor/junction_gen.cpp
    src/editor/junction_plate.cpp
    src/editor/junction_posts.cpp
    src/editor/junction_signals.cpp
    src/editor/street_section.cpp
    src/editor/street_paint.cpp
    src/editor/street_walk.cpp
    src/editor/street_objects.cpp
    src/editor/mesh_shapes.cpp
    src/editor/texture_index.cpp
    src/editor/spline_conform.cpp
    src/editor/editor_ground.cpp
    src/editor/editor_place_fx.cpp
    src/editor/terrain_polycut.cpp
    src/editor/editor_omsi_tools.cpp
    src/editor/map_packager.cpp
    src/core/fs_cow.cpp
    src/core/vfs_overlay.cpp
    src/net/coop_session.cpp
    src/net/online/wire.cpp
    src/net/online/smooth.cpp
    src/net/online/shape.cpp
    src/net/online/tail.cpp
    src/net/online/chat.cpp
    src/net/online/lobby.cpp
    src/net/online/play.cpp
    src/net/mcp_protocol.cpp
    src/net/mcp_server.cpp
    src/net/ai_link.cpp
    src/net/assistant_model.cpp
    src/net/coop_tunnel.cpp
    src/net/workshop.cpp
    src/editor/editor_tree_billboard.cpp
    src/gfx/gfx_factory.cpp
    src/gfx/gfx_backend.cpp
    src/gfx/gpu_choice.cpp
    src/gfx/debug_mesh.cpp
    src/gfx/dx12/common/dx12_common.cpp
    src/gfx/dx12/cube/device.cpp
    src/gfx/dx12/cube/frame.cpp
    src/gfx/dx12/cube/geometry.cpp
    src/gfx/dx12/cube/init.cpp
    src/gfx/dx12/cube/pipeline.cpp
    src/gfx/dx12/o3d/chunk.cpp
    src/gfx/dx12/o3d/csm.cpp
    src/gfx/dx12/o3d/device.cpp
    src/gfx/dx12/o3d/draw.cpp
    src/gfx/dx12/o3d/frame.cpp
    src/gfx/dx12/o3d/gl_render.cpp
    src/gfx/dx12/o3d/fxaa_post.cpp
    src/gfx/dx12/o3d/look_post.cpp
    src/gfx/dx12/o3d/ground.cpp
    src/gfx/dx12/o3d/init.cpp
    src/gfx/dx12/o3d/mesh.cpp
    src/gfx/dx12/o3d/pick.cpp
    src/gfx/dx12/o3d/pipeline.cpp
    src/gfx/dx12/o3d/screenshot.cpp
    src/gfx/dx12/o3d/sky.cpp
    src/gfx/dx12/o3d/surface_maps.cpp
    src/gfx/dx12/o3d/water.cpp
    src/gfx/dx12/o3d/wet_mirror.cpp
    src/gfx/dx12/o3d/street_water.cpp
    src/gfx/dx12/o3d/room_pictures.cpp
    src/material/surface_kind.cpp
    src/gfx/dx12/o3d/tree_crown.cpp
    src/gfx/dx12/o3d/far_textures.cpp
    src/gfx/dx12/o3d/visibility.cpp
    src/gfx/dx12/renderer/command.cpp
    src/gfx/dx12/renderer/depth.cpp
    src/gfx/dx12/renderer/device.cpp
    src/gfx/dx12/renderer/draw.cpp
    src/gfx/dx12/renderer/frame.cpp
    src/gfx/dx12/renderer/init.cpp
    src/gfx/dx12/renderer/mesh_upload.cpp
    src/gfx/dx12/renderer/overlay.cpp
    src/gfx/dx12/renderer/pipeline.cpp
    src/gfx/dx12/renderer/screenshot.cpp
    src/gfx/dx12/renderer/shutdown.cpp
    src/gfx/dx12/renderer/srv_heap.cpp
    src/gfx/dx12/renderer/swapchain.cpp
    src/gfx/dx12/texture/bc7_encode.cpp
    src/gfx/dx12/texture/dds_decode.cpp
    src/gfx/dx12/texture/load_dds.cpp
    src/gfx/dx12/texture/load_file.cpp
    src/gfx/dx12/texture/load_tga.cpp
    src/gfx/dx12/texture/load_wic.cpp
    src/gfx/dx12/texture/load_cpu.cpp
    src/gfx/dx12/texture/resolve.cpp
    src/gfx/dx12/texture/upload.cpp

    src/ui/launcher.cpp
    src/ui/launcher_beamng.cpp
    src/ui/bus_picker.cpp
    src/ui/asset_search.cpp
    src/ui/map_objects.cpp
    src/ui/i18n_lit.cpp
    src/ui/i18n_more.cpp
    src/ui/loading_screen.cpp
    src/ui/discord_presence.cpp
    src/ui/editor_side_panel_build.cpp
    src/ui/editor_side_panel_views.cpp
    src/ui/editor_side_panel_handlers.cpp
    src/ui/editor_side_panel_win32.cpp
    src/ui/editor_prop_dialogs.cpp
    src/ui/spline_creator_dialog.cpp
    src/ui/editor_adjust_hud.cpp
    src/ui/editor_map_text_editor.cpp
    src/ui/editor_session_log.cpp
    src/ui/imgui_overlay.cpp
    src/ui/editor_side_panel_imgui.cpp
    src/ui/option_demo.cpp
    src/ui/street_menu.cpp
    src/ui/map_editor_imgui_panel.cpp
    src/ui/map_hub.cpp
    src/ui/route_import_window.cpp
    src/ui/hof_window.cpp
    src/ui/zone_tool.cpp
    src/ui/house_options.cpp
    src/ui/object_list_window.cpp
    src/ui/disk_window.cpp
    src/ui/map_place.cpp
    src/ui/cleaner_window.cpp
    src/editor/omsi_cleaner.cpp
    src/ui/tiles_delete_window.cpp
    src/ui/send_log_window.cpp
    src/ui/workshop_window.cpp
    src/ui/texture_options.cpp
    src/ui/provider_picker.cpp
    src/ui/route_preview_window.cpp
    src/ui/own_line_window.cpp
    src/ui/map_merge_ui.cpp
    src/ui/proton_window.cpp
    src/ui/perf_panel.cpp
    src/ui/monitors.cpp
    src/ui/display_mode.cpp
    src/gfx/upscale.cpp
    src/gfx/streamline.cpp
    src/gfx/dx12/o3d/temporal.cpp
    src/ui/second_window.cpp
    src/ui/second_view.cpp
    src/ui/path_editor_panel.cpp
    src/ui/win32_dark.cpp
    src/ui/editor_shortcuts.cpp
    src/ui/ultralight_overlay.cpp
    src/ui/ultralight_html_dialog.cpp
    src/ui/map_editor_ultralight_panel.cpp
    src/ui/detail/imgui_impl_win32.cpp
    src/third_party/imgui_gl3/imgui_impl_opengl3.cpp
    src/gfx/gl/gl_api.cpp
    src/gfx/gl/gl_mirror.cpp
)

target_include_directories(omsi_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/miniz
)

add_library(omsi_miniz STATIC ../third_party/miniz/miniz.c)
target_include_directories(omsi_miniz PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/miniz)

# zstd's own single-file decoder (third_party/zstd): the parquet files of the world's building atlas.
add_library(omsi_zstd STATIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zstd/zstddeclib.c)

target_link_libraries(omsi_core PUBLIC glfw imgui::imgui omsi_miniz omsi_zstd)
# miniaudio (vendored, third_party/miniaudio): world 3D sound. Used by src/sound/world_sound*.cpp.
target_include_directories(omsi_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

if(WIN32)
    target_link_libraries(omsi_core PUBLIC d3d12 dxgi d3dcompiler opengl32 comctl32 winhttp windowscodecs ole32 winmm dbghelp)
    if(EXISTS "${OMSI_ULTRALIGHT_ROOT}/include/Ultralight/Ultralight.h")
        target_compile_definitions(omsi_core PUBLIC OMSI_ULTRALIGHT_UI=1)
        # Hot-reloadable HTML/JS UI (edit assets, press F5 — no C++ rebuild).
        string(REPLACE "\\" "/" OMSI_UI_ASSETS_DIR_NORM "${CMAKE_SOURCE_DIR}/assets/ui/map_editor")
        target_compile_definitions(omsi_core PUBLIC "OMSI_UI_ASSETS_DIR=\"${OMSI_UI_ASSETS_DIR_NORM}\"")
        target_include_directories(omsi_core PUBLIC "${OMSI_ULTRALIGHT_ROOT}/include")
        target_link_directories(omsi_core PUBLIC "${OMSI_ULTRALIGHT_ROOT}/lib")
        target_link_libraries(omsi_core PUBLIC AppCore Ultralight UltralightCore WebCore)
    else()
        message(WARNING "Ultralight SDK not found at ${OMSI_ULTRALIGHT_ROOT} — map editor web UI disabled")
    endif()
endif()

if(OMSI_BUILD_VULKAN)
    find_package(Vulkan REQUIRED)
    target_compile_definitions(omsi_core PUBLIC OMSI_GFX_VULKAN)
    target_sources(omsi_core PRIVATE src/gfx/vulkan/vk_renderer.cpp)
    target_link_libraries(omsi_core PUBLIC Vulkan::Vulkan)
endif()

add_executable(omsi_f4_viewer
    src/app/main.cpp
    src/app/big_blocks.cpp
    src/app/crash_report.cpp
    src/app/hello_cube_app.cpp
    src/app/hello_o3d_app.cpp
    src/app/map_editor_app.cpp
    src/app/start_menu.cpp
    src/app/beamng_main.cpp
    src/app/map_editor_math.cpp
    src/app/spline_creator_app.cpp
    src/app/seh_invoke.cpp
    src/app/updater.cpp
    src/app/vehicle_pack.cpp
    src/app/streetview.cpp
    src/app/play_photo.cpp
    src/app/earth3d.cpp
    src/app/earth3d_export.cpp
    res/feditor.rc
)
target_link_libraries(omsi_f4_viewer PRIVATE omsi_core)
if(MSVC)
    target_compile_options(omsi_f4_viewer PRIVATE /bigobj)
endif()
# openOMSI's own vehicle simulation (third_party/openOMSI, AGPL-3.0) as a Rust DLL behind a C ABI
# (ffi/omsi_vehicle_ffi, include/omsi/vehicle/oo_vehicle.h). Delay-loaded: the editor checks the DLL
# is there before the first call and falls back to the C++ vehicle runtime when it is not.
find_program(OMSI_CARGO cargo HINTS "$ENV{USERPROFILE}/.cargo/bin")
set(OMSI_OO_DIR "${CMAKE_SOURCE_DIR}/ffi/omsi_vehicle_ffi")
if(WIN32 AND OMSI_CARGO AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/openOMSI/Cargo.toml")
    set(OMSI_OO_OUT "${OMSI_OO_DIR}/target/release")
    add_custom_target(omsi_vehicle_ffi ALL
        # Without the project's name in the environment: the crates with C code watch it, and a cargo run by hand
        # in between rebuilt the whole simulation (minutes) with nothing changed.
        COMMAND ${CMAKE_COMMAND} -E env --unset=VSTEL_MSBuildProjectFullPath
                "${OMSI_CARGO}" build --release --lib --manifest-path "${OMSI_OO_DIR}/Cargo.toml"
        WORKING_DIRECTORY "${OMSI_OO_DIR}"
        BYPRODUCTS "${OMSI_OO_OUT}/omsi_vehicle_ffi.dll" "${OMSI_OO_OUT}/omsi_vehicle_ffi.dll.lib"
        COMMENT "cargo build openOMSI vehicle simulation"
        USES_TERMINAL)
    add_dependencies(omsi_f4_viewer omsi_vehicle_ffi)
    target_link_libraries(omsi_f4_viewer PRIVATE "${OMSI_OO_OUT}/omsi_vehicle_ffi.dll.lib" delayimp)
    target_link_options(omsi_f4_viewer PRIVATE "/DELAYLOAD:omsi_vehicle_ffi.dll")
    add_custom_command(TARGET omsi_f4_viewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OMSI_OO_OUT}/omsi_vehicle_ffi.dll"
                "$<TARGET_FILE_DIR:omsi_f4_viewer>")
else()
    message(WARNING "cargo or third_party/openOMSI not found: the editor bus uses the C++ vehicle runtime")
    target_sources(omsi_f4_viewer PRIVATE src/vehicle/oo_vehicle_stub.cpp)
endif()

# SMAA post-process shader, read at start-up beside the .exe
add_custom_command(TARGET omsi_f4_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:omsi_f4_viewer>/third_party/smaa"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/smaa/smaa_dx12.hlsl"
            "${CMAKE_SOURCE_DIR}/third_party/smaa/SMAA.hlsl" "$<TARGET_FILE_DIR:omsi_f4_viewer>/third_party/smaa/"
    COMMAND ${CMAKE_COMMAND} "-DFROM=${CMAKE_SOURCE_DIR}/assets"
            "-DTO=$<TARGET_FILE_DIR:omsi_f4_viewer>/assets"
            -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake")
# AMD FSR 1 (shader text read at start-up) and FSR 3.1 (its signed DLL beside the .exe), with their licences
add_custom_command(TARGET omsi_f4_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DFROM=${CMAKE_SOURCE_DIR}/third_party/fsr1"
            "-DTO=$<TARGET_FILE_DIR:omsi_f4_viewer>/third_party/fsr1"
            -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:omsi_f4_viewer>/third_party/fsr31"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fsr31/LICENSE.txt"
            "$<TARGET_FILE_DIR:omsi_f4_viewer>/third_party/fsr31/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/fsr31/amd_fidelityfx_dx12.dll"
            "$<TARGET_FILE_DIR:omsi_f4_viewer>/")
# map dependency scanner (Python) used by Archivo > Empaquetar mapa
add_custom_command(TARGET omsi_f4_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DFROM=${CMAKE_SOURCE_DIR}/tools/map_dependency_scanner"
            "-DTO=$<TARGET_FILE_DIR:omsi_f4_viewer>/tools/map_dependency_scanner"
            -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake")
# Hong Kong's 3D buildings: what fetches and prepares them (Python, run from the route window)
add_custom_command(TARGET omsi_f4_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DFROM=${CMAKE_SOURCE_DIR}/tools/hk_3d_buildings"
            "-DTO=$<TARGET_FILE_DIR:omsi_f4_viewer>/tools/hk_3d_buildings"
            -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake")
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" OMSI_F4_SRC_DIR_SCAN)
target_compile_definitions(omsi_f4_viewer PRIVATE OMSI_F4_SOURCE_DIR_W=L"${OMSI_F4_SRC_DIR_SCAN}")
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" OMSI_F4_SRC_DIR)
target_compile_definitions(omsi_f4_viewer PRIVATE "OMSI_F4_SOURCE_DIR=\"${OMSI_F4_SRC_DIR}\"")
if(WIN32)
    target_sources(omsi_f4_viewer PRIVATE src/app/omsi_f4_viewer.manifest)
    # Graphics backends (docs/GFX_BACKENDS.md): d3d12.dll / dxgi.dll are delay-loaded so --gfx vulkan can
    # preload vkd3d-proton + DXVK dxgi from <exe>/vkd3d before the renderer binds to them.
    target_link_libraries(omsi_f4_viewer PRIVATE delayimp)
    # (opengl32 too: it pulls dxgi.dll in at start-up, which kept the Vulkan backend from preloading vkd3d)
    # no console window behind the editor (main() stays the entry; see open_console in main.cpp)
    target_link_options(omsi_f4_viewer PRIVATE "/SUBSYSTEM:WINDOWS" "/ENTRY:mainCRTStartup")
    target_link_options(omsi_f4_viewer PRIVATE "/DELAYLOAD:d3d12.dll" "/DELAYLOAD:dxgi.dll" "/DELAYLOAD:opengl32.dll")
    if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/vkd3d")
        add_custom_command(TARGET omsi_f4_viewer POST_BUILD
            COMMAND ${CMAKE_COMMAND} "-DFROM=${CMAKE_SOURCE_DIR}/third_party/vkd3d"
                    "-DTO=$<TARGET_FILE_DIR:omsi_f4_viewer>/vkd3d"
                    -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake")
    endif()
endif()

add_executable(omsi_spline_creator WIN32
    src/app/spline_creator_main.cpp
    src/app/spline_creator_app.cpp
)
target_link_libraries(omsi_spline_creator PRIVATE omsi_core)
if(WIN32)
    target_sources(omsi_spline_creator PRIVATE src/app/omsi_f4_viewer.manifest)
endif()

if(MSVC)
    target_compile_options(omsi_core PRIVATE /W4 "/permissive-" /utf-8 /MP /Zc:inline)
    target_compile_options(omsi_f4_viewer PRIVATE /W4 "/permissive-" /utf-8 /MP /Zc:inline)
# map_editor_app.cpp is one huge function (every .inc.cpp module): /MP cannot split it, so the optimizer and code
# generator get 8 threads inside that file instead of the default 4
target_compile_options(omsi_f4_viewer PRIVATE $<$<CONFIG:Release>:/cgthreads8>)
    target_compile_options(omsi_spline_creator PRIVATE /W4 "/permissive-" /utf-8 /MP /Zc:inline)
    # Trying a change: the optimizer takes most of the time map_editor_app.cpp needs. Never for a published version.
    option(OMSI_QUICK_BUILD "Leave the editor's one huge file unoptimized" OFF)
    if(OMSI_QUICK_BUILD)
        set_source_files_properties(src/app/map_editor_app.cpp PROPERTIES COMPILE_OPTIONS "/Od;/Ob0")
    endif()
    # One function of seven thousand lines took the optimizer five and a half minutes; this way half a minute.
    set_source_files_properties(src/editor/junction_gen.cpp PROPERTIES COMPILE_OPTIONS "/d2ReducedOptimizeHugeFunctions")
    # Release had no debug info, so omsi_f4_viewer.pdb was stale and crash_report.txt / minidumps named the
    # wrong functions and lines. /Z7 embeds symbols in the objects (safe with /MP) and does not change codegen.
    # REF+ICF are the same link options Release used without /DEBUG, so the code layout is unchanged.
    target_compile_options(omsi_core PRIVATE $<$<CONFIG:Release>:/Z7>)
    target_compile_options(omsi_f4_viewer PRIVATE $<$<CONFIG:Release>:/Z7>)
    target_link_options(omsi_f4_viewer PRIVATE $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>)
else()
    target_compile_options(omsi_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(omsi_f4_viewer PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(omsi_spline_creator PRIVATE -Wall -Wextra -Wpedantic)
endif()

foreach(_spline_ui_tgt IN ITEMS omsi_f4_viewer omsi_spline_creator)
    add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets"
        COMMENT "Deploy spline tool icons for ${_spline_ui_tgt}")
    foreach(_icon IN ITEMS spline_pencil_tool.png spline_icon_espejar.png spline_icon_flip.png spline_icon_delete.png
            spline_icon_select.png spline_icon_texture.png spline_icon_path.webp)
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_SOURCE_DIR}/assets/${_icon}"
                "$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/${_icon}")
    endforeach()
    if(EXISTS "${OMSI_ULTRALIGHT_ROOT}/bin/Ultralight.dll")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${OMSI_ULTRALIGHT_ROOT}/bin"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy Ultralight runtime for ${_spline_ui_tgt}")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${CMAKE_SOURCE_DIR}/assets/ui/map_editor"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/ui/map_editor"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy map editor web UI for ${_spline_ui_tgt}")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${CMAKE_SOURCE_DIR}/assets/ui/shared"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/ui/shared"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy shared web UI CSS for ${_spline_ui_tgt}")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${CMAKE_SOURCE_DIR}/assets/ui/launcher"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/ui/launcher"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy launcher web UI for ${_spline_ui_tgt}")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${CMAKE_SOURCE_DIR}/assets/ui/spline_creator"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/ui/spline_creator"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy spline creator web UI for ${_spline_ui_tgt}")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${CMAKE_SOURCE_DIR}/assets/ui/map_text_editor"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/ui/map_text_editor"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy .map text editor web UI for ${_spline_ui_tgt}")
        add_custom_command(TARGET ${_spline_ui_tgt} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DFROM=${OMSI_ULTRALIGHT_ROOT}/resources"
                "-DTO=$<TARGET_FILE_DIR:${_spline_ui_tgt}>/assets/ui/map_editor/resources"
                -P "${CMAKE_SOURCE_DIR}/cmake/copy_changed.cmake"
            COMMENT "Deploy Ultralight resources for ${_spline_ui_tgt}")
    endif()
endforeach()

add_executable(autofill_path_geometry_test src/test/autofill_path_geometry_test.cpp)
target_link_libraries(autofill_path_geometry_test PRIVATE omsi_core)
if(MSVC)
    target_compile_options(autofill_path_geometry_test PRIVATE /W4 "/permissive-")
else()
    target_compile_options(autofill_path_geometry_test PRIVATE -Wall -Wextra -Wpedantic)
endif()

# one crossing against its aerial, made again in a second: for trying how it is read (OMSI_CROSS_DUMP writes them)
add_executable(cross_sim src/test/cross_sim.cpp)
target_link_libraries(cross_sim PRIVATE omsi_core gdiplus)
add_executable(ways_out_test src/test/ways_out_test.cpp)
target_include_directories(ways_out_test PRIVATE include)
add_executable(sco_texture_test EXCLUDE_FROM_ALL src/test/sco_texture_test.cpp)
target_link_libraries(sco_texture_test PRIVATE omsi_core)
add_executable(map_assistant_test EXCLUDE_FROM_ALL src/test/map_assistant_test.cpp src/editor/map_assistant.cpp)
target_include_directories(map_assistant_test PRIVATE include)
# The messages an AI that connects sends, their answers, and what a model of one's own may answer (no network)
add_executable(mcp_test EXCLUDE_FROM_ALL src/test/mcp_test.cpp)
# Playing together, on a simulated network that delays, loses and damages (no sockets; it also builds on Linux)
add_executable(online_test EXCLUDE_FROM_ALL src/test/online_test.cpp)
target_link_libraries(online_test PRIVATE omsi_core)
target_link_libraries(mcp_test PRIVATE omsi_core)
add_executable(netex_test EXCLUDE_FROM_ALL src/test/netex_test.cpp)
target_link_libraries(netex_test PRIVATE omsi_core)
# Houses from their measures, and a vehicle's numbers in a copy of one's own (both also build on Linux)
add_executable(own_building_test EXCLUDE_FROM_ALL src/test/own_building_test.cpp)
target_link_libraries(own_building_test PRIVATE omsi_core)
add_executable(vehicle_tune_test EXCLUDE_FROM_ALL src/test/vehicle_tune_test.cpp)
target_link_libraries(vehicle_tune_test PRIVATE omsi_core)
# What no map uses in the OMSI folder, over one it makes up (also builds on Linux)
add_executable(omsi_cleaner_test EXCLUDE_FROM_ALL src/test/omsi_cleaner_test.cpp src/editor/omsi_cleaner.cpp)
target_include_directories(omsi_cleaner_test PRIVATE include)
add_executable(route_map_gen_test src/test/route_map_gen_test.cpp)
target_link_libraries(route_map_gen_test PRIVATE omsi_core)

# Proton Bus maps: out of a map and into one, from the console
add_executable(proton_test src/test/proton_test.cpp)
target_link_libraries(proton_test PRIVATE omsi_core)
add_executable(beamng_test src/test/beamng_test.cpp)
target_link_libraries(beamng_test PRIVATE omsi_core)

# Euro Truck Simulator 2 maps: both ways, with small files it makes itself; or a real map from the console
add_executable(ets2_test src/test/ets2_test.cpp)
target_link_libraries(ets2_test PRIVATE omsi_core)

add_executable(junction_gen_test src/test/junction_gen_test.cpp)
target_link_libraries(junction_gen_test PRIVATE omsi_core)
add_executable(game_text_test src/test/game_text_test.cpp)
target_link_libraries(game_text_test PRIVATE omsi_core)

add_executable(unicode_paths_test src/test/unicode_paths_test.cpp)
target_include_directories(unicode_paths_test PRIVATE src)
target_link_libraries(unicode_paths_test PRIVATE omsi_core)
if(MSVC)
    target_compile_options(unicode_paths_test PRIVATE /utf-8)
endif()

add_executable(spline_conform_test src/test/spline_conform_test.cpp)
target_link_libraries(spline_conform_test PRIVATE omsi_core)

add_executable(bng_parse_test src/test/bng_parse_test.cpp)
target_link_libraries(bng_parse_test PRIVATE omsi_core)

add_executable(spline_attach_parse_test src/test/spline_attach_parse_test.cpp)
target_link_libraries(spline_attach_parse_test PRIVATE omsi_core)
if(MSVC)
    target_compile_options(spline_attach_parse_test PRIVATE /W4 "/permissive-")
else()
    target_compile_options(spline_attach_parse_test PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(tile_labels_test src/test/tile_labels_test.cpp)
target_link_libraries(tile_labels_test PRIVATE omsi_core)

add_executable(tile_stream_load_test src/test/tile_stream_load_test.cpp)
target_link_libraries(tile_stream_load_test PRIVATE omsi_core)

# [worldcoordinates] tile grid against Spandau's crossing joints (and classic 300 m maps unchanged).
add_executable(occlusion_test src/test/occlusion_test.cpp)
target_include_directories(occlusion_test PRIVATE src)
add_executable(window_interior_test src/test/window_interior_test.cpp)
target_include_directories(window_interior_test PRIVATE src)
target_link_libraries(window_interior_test PRIVATE d3d11 d3dcompiler)
add_executable(keep_fps_test src/test/keep_fps_test.cpp)
target_include_directories(keep_fps_test PRIVATE include)
add_executable(wc_tile_grid_test src/test/wc_tile_grid_test.cpp)
target_link_libraries(wc_tile_grid_test PRIVATE omsi_core)

# OMSI .osc coverage over the installed game (Sceneryobjects + Vehicles).
add_executable(osc_script_test src/test/osc_script_test.cpp)
target_link_libraries(osc_script_test PRIVATE omsi_core)
if(MSVC)
    target_compile_options(osc_script_test PRIVATE /W4 "/permissive-")
else()
    target_compile_options(osc_script_test PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MSVC)
    target_compile_options(tile_stream_load_test PRIVATE /W4 "/permissive-" /utf-8)
else()
    target_compile_options(tile_stream_load_test PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(omsi_o3d_microbench src/test/o3d_microbench.cpp)
target_link_libraries(omsi_o3d_microbench PRIVATE omsi_core)
if(MSVC)
    target_compile_options(omsi_o3d_microbench PRIVATE /W4 "/permissive-" /utf-8)
else()
    target_compile_options(omsi_o3d_microbench PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MSVC)
    # __try in seh_invoke.cpp cannot share a PCH TU that pulls C++ objects into that function.
    set_source_files_properties(src/app/seh_invoke.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    set(_omsi_pch "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.hpp")
    foreach(_omsi_tgt IN ITEMS omsi_core omsi_f4_viewer omsi_spline_creator
            autofill_path_geometry_test spline_attach_parse_test
            tile_stream_load_test omsi_o3d_microbench)
        target_precompile_headers(${_omsi_tgt} PRIVATE "${_omsi_pch}")
    endforeach()
endif()

# Eighteen languages of texts: more sections than a plain object file holds.
if(MSVC)
  set_source_files_properties(src/ui/i18n_lit.cpp src/ui/i18n_more.cpp src/routegen/route_map_gen.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
endif()

add_executable(trip_planner_test EXCLUDE_FROM_ALL src/test/trip_planner_test.cpp src/tt/trip_planner.cpp)
target_include_directories(trip_planner_test PRIVATE include)

add_executable(house_gen_test EXCLUDE_FROM_ALL src/test/house_gen_test.cpp src/editor/house_gen.cpp src/editor/house_save.cpp src/o3d/o3d_writer.cpp)
target_include_directories(house_gen_test PRIVATE include)

# What is shared of a map in the Workshop, what is not believed of what comes back (and the round over the net, with a server on this PC)
add_executable(workshop_test EXCLUDE_FROM_ALL src/test/workshop_test.cpp)
target_link_libraries(workshop_test PRIVATE omsi_core)
