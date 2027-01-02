cmake_minimum_required(VERSION 3.21)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" "${CMAKE_CURRENT_SOURCE_DIR}/ENGINE_VERSION")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APEX_RELAY_VERSION)
string(STRIP "${APEX_RELAY_VERSION}" APEX_RELAY_VERSION)
if(NOT APEX_RELAY_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a three-component Apex Relay version.")
endif()
project(ApexRelay VERSION "${APEX_RELAY_VERSION}" LANGUAGES C CXX)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/ENGINE_VERSION" APEX_RELAY_ENGINE_VERSION)
string(STRIP "${APEX_RELAY_ENGINE_VERSION}" APEX_RELAY_ENGINE_VERSION)
if(NOT APEX_RELAY_ENGINE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "ENGINE_VERSION must contain a three-component JSD version.")
endif()
set(RACE_ENGINE "${CMAKE_CURRENT_SOURCE_DIR}/game-engine" CACHE PATH "Path to the compatible JSD Game Engine source tree")
if(NOT EXISTS "${RACE_ENGINE}/JSD_PROJECT.json" OR NOT EXISTS "${RACE_ENGINE}/include/frontier/renderer.hpp")
    message(FATAL_ERROR "Pass -DRACE_ENGINE=/path/to/the/extracted/jsd-game-engine source tree.")
endif()
file(READ "${RACE_ENGINE}/JSD_PROJECT.json" ENGINE_MANIFEST)
string(JSON ENGINE_ID GET "${ENGINE_MANIFEST}" project_id)
string(JSON ENGINE_VERSION GET "${ENGINE_MANIFEST}" version)
if(NOT ENGINE_ID STREQUAL "jsd.engine" OR NOT ENGINE_VERSION STREQUAL APEX_RELAY_ENGINE_VERSION)
    message(FATAL_ERROR "Apex Relay requires the JSD ${APEX_RELAY_ENGINE_VERSION} source tree, received ${ENGINE_ID} ${ENGINE_VERSION}.")
endif()
set(JSD_BUILD_TESTS OFF CACHE BOOL "Build JSD tests")
if(WIN32 AND JSD_NATIVE_D3D11)
    message(FATAL_ERROR "Apex Relay requires Direct3D 12. Reconfigure with JSD_NATIVE_D3D11=OFF.")
endif()
include(cmake/BuildPython.cmake)
add_subdirectory("${RACE_ENGINE}" jsd EXCLUDE_FROM_ALL)
include(cmake/Release.cmake)
set(RACE_COMPONENT game CACHE STRING "Configure the game or an individual source component")
set_property(CACHE RACE_COMPONENT PROPERTY STRINGS game world vehicles game-assets car-assets)
if(NOT RACE_COMPONENT MATCHES "^(game|world|vehicles|game-assets|car-assets)$")
    message(FATAL_ERROR "RACE_COMPONENT must be game, world, vehicles, game-assets or car-assets.")
endif()

# Source component compatibility is independent of the player build version.
set(APEX_COMPONENT_VERSION "0.0.1")
function(add_apex_component name)
    set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/${name}/APEX_COMPONENT.json")
    if(NOT EXISTS "${manifest}")
        message(FATAL_ERROR "Extract the ${name} source package into ${CMAKE_CURRENT_SOURCE_DIR}.")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
    file(READ "${manifest}" metadata)
    string(JSON component GET "${metadata}" component)
    string(JSON version GET "${metadata}" version)
    if(NOT component STREQUAL name OR NOT version STREQUAL APEX_COMPONENT_VERSION)
        message(FATAL_ERROR "Expected ${name} ${APEX_COMPONENT_VERSION}, received ${component} ${version}.")
    endif()
    add_subdirectory("${name}")
endfunction()

function(relay_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /bigobj /permissive- /EHsc)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

if(RACE_COMPONENT MATCHES "^(game|vehicles|car-assets)$")
    include(cmake/VehicleImport.cmake)
endif()
if(RACE_COMPONENT MATCHES "^(game-assets|car-assets)$")
    add_apex_component("${RACE_COMPONENT}")
    return()
endif()
add_apex_component(apex-world)
if(RACE_COMPONENT STREQUAL "game")
    include(cmake/SalvageFleet.cmake)
endif()
add_custom_target(relay-world-build DEPENDS relay-world)
if(RACE_COMPONENT STREQUAL "world")
    return()
endif()
add_apex_component(apex-car-models)
add_executable(relay-engine-preview EXCLUDE_FROM_ALL tools/engine_preview.cpp)
target_link_libraries(relay-engine-preview PRIVATE relay-vehicles)
add_custom_target(relay-vehicles-build DEPENDS relay-vehicles)
if(RACE_COMPONENT STREQUAL "vehicles")
    return()
endif()
add_apex_component(game-assets)
add_apex_component(car-assets)

add_library(relay-simulation STATIC
    src/career.cpp
    src/race_records.cpp
    src/racing_line.cpp
    src/traffic.cpp
    src/parked_traffic.cpp
    src/race.cpp
    src/render_samples.cpp
    src/benchmark_telemetry.cpp
    src/graphics.cpp
    src/race/checkpoint.cpp
    src/race/collisions.cpp
    src/race/grid.cpp
    src/race/indicators.cpp
    src/race/roadside.cpp
    src/race/recovery.cpp
    src/race/airport_access.cpp
    src/race/progress.cpp)
target_link_libraries(relay-simulation PUBLIC relay-vehicles)
if(WIN32)
    target_link_libraries(relay-simulation PRIVATE pdh)
endif()
target_include_directories(relay-simulation PUBLIC src)

option(RACE_MSVC_C1001_COMPAT "Use conservative MSVC code generation for the race files on a C1001 retry" OFF)
if(RACE_MSVC_C1001_COMPAT AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    # Keep the workaround on the two race files named around the compiler crash.
    set_property(SOURCE src/race/roadside.cpp src/race/progress.cpp APPEND PROPERTY
        COMPILE_OPTIONS /Od /Ob0 /Oi-)
endif()

# stb_vorbis 1.22, pinned to f0569113c93ad095470c54bf34a17b36646bbbb5.
add_library(relay-vorbis OBJECT src/third_party/stb_vorbis.c)
target_compile_definitions(relay-vorbis PRIVATE STB_VORBIS_NO_STDIO STB_VORBIS_NO_PUSHDATA_API STB_VORBIS_NO_INTEGER_CONVERSION)
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_compile_options(relay-vorbis PRIVATE -Wno-tautological-compare)
endif()

add_executable(apex-relay
    src/main.cpp
    src/scene.cpp
    src/audio.cpp
    src/music.cpp
    src/hud.cpp
    src/hud/text_images.cpp
    src/app/capture_game.cpp
    src/app/capture_workshop.cpp
    src/app/city_preload.cpp
    src/app/display.cpp
    src/app/driving_condition.cpp
    src/app/drive_benchmark.cpp
    src/app/game.cpp
    src/app/game_career.cpp
    src/app/game_driving.cpp
    src/app/game_frame.cpp
    src/app/game_loading.cpp
    src/app/game_menu.cpp
    src/app/game_new_career.cpp
    src/app/game_options.cpp
    src/app/game_safehouse.cpp
    src/app/game_session.cpp
    src/app/input.cpp
    src/app/launch_splash.cpp
    src/app/loading_screen.cpp
    src/app/performance_trace.cpp
    src/app/preferences.cpp
    src/app/render_profile.cpp
    src/app/route_profile.cpp
    src/app/renderer_check.cpp
    src/app/run.cpp
    src/app/verify_city.cpp
    src/app/verify_session.cpp
    src/hud/career.cpp
    src/hud/career_roster.cpp
    src/hud/career_status.cpp
    src/hud/vehicle_diagram.cpp
    src/hud/career_progress.cpp
    src/hud/driving.cpp
    src/hud/graphics_menus.cpp
    src/hud/map_symbols.cpp
    src/hud/menus.cpp
    src/hud/paint_shop.cpp
    src/hud/radio.cpp
    src/hud/title.cpp
    src/hud/music_credits.cpp
    src/hud/workshop.cpp
    src/hud/world_map.cpp
    src/scene/aircraft.cpp
    src/scene/airport.cpp
    src/scene/metro.cpp
    src/scene/city_lighting.cpp
    src/scene/street_lighting.cpp
    src/scene/vehicle_rear_lighting.cpp
    src/scene/vehicle_headlighting.cpp
    src/scene/parked_cars.cpp
    src/scene/career_portraits.cpp
    src/scene/city_visibility.cpp
    src/scene/driving_view.cpp
    src/scene/garage_view.cpp
    src/scene/navigation_art.cpp
    src/scene/pedestrians.cpp
    src/scene/race_effects.cpp)
target_link_libraries(apex-relay PRIVATE relay-simulation relay-vorbis)
add_custom_command(TARGET apex-relay POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/Apex-Relay-Music-Credits.html"
        "$<TARGET_FILE_DIR:apex-relay>/Apex-Relay-Music-Credits.html"
    VERBATIM)
target_compile_definitions(apex-relay PRIVATE APEX_RELAY_VERSION="${PROJECT_VERSION}")
# Keep the icon available before any asset packs or graphics devices are loaded.
if(WIN32)
    enable_language(RC)
    set(APEX_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/desktop/apex-relay.ico")
    configure_file(desktop/apex-relay.rc.in "${CMAKE_CURRENT_BINARY_DIR}/apex-relay.rc" @ONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/apex-relay.rc"
        PROPERTIES OBJECT_DEPENDS "${APEX_ICON_FILE}")
    target_sources(apex-relay PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/apex-relay.rc")
else()
    set(apex_icon "${CMAKE_CURRENT_SOURCE_DIR}/desktop/icons/apex-relay-128.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${apex_icon}")
    file(READ "${apex_icon}" icon_hex HEX)
    string(REGEX REPLACE "(..)" "0x\\1," icon_bytes "${icon_hex}")
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/apex_icon.inc" CONTENT "@icon_bytes@" @ONLY)
    target_include_directories(apex-relay PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
endif()

# Remove known retired files from pre-existing runtime output directories.
set(retired_assets startup/relay-opening.film startup/relay-race-opening.film racing-splash.jpg startup/daybreak-garage.jpg airflow-credits.txt airflow.film opening.avi opening-river.avi opening-market.avi opening-tramway.avi
    opening-lakeshore.avi opening-orchard.avi opening-rainline.avi opening-exchange.avi
    opening-quayside.avi opening-last-train.avi opening-after-hours.avi opening-crosswind.avi opening-blue-hour.avi
    glassport/materials/asphalt-aged.png
    glassport/materials/asphalt-chip.png
    glassport/materials/asphalt-fine.png
    glassport/materials/asphalt-open.png
    glassport/materials/asphalt-sealed.png
    glassport/materials/birch-canopy.png
    glassport/materials/clay-pavers.png
    glassport/materials/concrete-pavement.png
    glassport/materials/granite-fans.png
    glassport/materials/junction-asphalt.png
    glassport/materials/limestone-flags.png
    glassport/materials/orchard-canopy.png
    glassport/materials/plane-canopy.png
    glassport/materials/road-patch.png
    glassport/materials/willow-canopy.png
    glassport/scans/asphalt/arm.png
    glassport/scans/asphalt/diff.jpg
    glassport/scans/asphalt/nor_gl.jpg
    glassport/scans/asphalt-repair/arm.png
    glassport/scans/asphalt-repair/diff.jpg
    glassport/scans/asphalt-repair/nor_gl.jpg
    audio/compact-idle.wav
    audio/compact-mid.wav
    audio/compact-high.wav
    audio/sport-idle.wav
    audio/sport-mid.wav
    audio/sport-high.wav
    audio/service-brake.wav
    audio/handbrake.wav
    audio/v8-idle.wav
    audio/v8-mid.wav
    audio/v8-high.wav)
list(TRANSFORM retired_assets PREPEND "$<TARGET_FILE_DIR:apex-relay>/assets/")
set(relay_stage_facades)
if(TARGET relay-facades)
    get_target_property(facade_mips relay-facades RELAY_COMPILED_OUTPUTS)
    # Keep long lists of material paths out of cmd.exe and copy only the
    # active catalog. file(COPY) preserves timestamps for incremental builds.
    set(stage_script "${CMAKE_CURRENT_BINARY_DIR}/stage-facades-$<CONFIG>.cmake")
    file(GENERATE OUTPUT "${stage_script}" CONTENT
        "set(mips [==[${facade_mips}]==])\nfile(COPY \${mips} DESTINATION [==[$<TARGET_FILE_DIR:apex-relay>/assets/glassport/materials]==])\n")
    set(relay_stage_facades COMMAND "${CMAKE_COMMAND}" -P "${stage_script}")
endif()
add_custom_target(relay-assets
    COMMAND "${CMAKE_COMMAND}" -E rm -f ${retired_assets}
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:apex-relay>/assets/cinematics"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:apex-relay>/assets/cars"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:apex-relay>/assets/loading"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:apex-relay>/assets/vehicles"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "$<TARGET_FILE_DIR:apex-relay>/assets/audio/engines"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/game-assets/assets" "$<TARGET_FILE_DIR:apex-relay>/assets"
    COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B "${RELAY_PACK_TOOL}" loose-vehicles
        --glb-cars "${APEX_GLB_BUILD}" --out "$<TARGET_FILE_DIR:apex-relay>/assets"
    ${relay_stage_facades}
    VERBATIM)
if(TARGET relay-facades)
    add_dependencies(relay-assets relay-facades)
endif()
option(RACE_COPY_LOOSE_ASSETS "Copy raw assets for development runs" ON)
if(RACE_COPY_LOOSE_ASSETS)
    add_dependencies(apex-relay relay-assets)
endif()

relay_warnings(relay-simulation)
relay_warnings(apex-relay)

if(WIN32)
    if(NOT JSD_NATIVE_D3D11)
        jsd_use_d3d12_runtime(apex-relay)
    endif()
    if(MINGW)
        target_link_options(apex-relay PRIVATE -municode)
    endif()
    # Keep the launcher and test executables in the same configuration-specific directory.
    set(relay_output "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
    set_target_properties(apex-relay PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${relay_output}")
    file(GENERATE OUTPUT "${relay_output}/apex-relay-runtime.txt" CONTENT "$<TARGET_FILE_NAME:SDL2::SDL2>\n")
    add_custom_target(relay-runtime
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:apex-relay>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL2::SDL2>" "$<TARGET_FILE_DIR:apex-relay>"
        VERBATIM)
    add_dependencies(apex-relay relay-runtime)
endif()

relay_configure_release()

# Strip unreachable compiled code only. Asset names are resolved at runtime
# by the vehicle and district catalogs and must not be pruned by filename.
foreach(target IN ITEMS apex-relay relay-simulation relay-vehicles relay-world jsd-engine-objects relay-vorbis)
    if(TARGET ${target})
        if(MSVC)
            target_compile_options(${target} PRIVATE "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/Gy;/Gw>")
        elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(${target} PRIVATE "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-ffunction-sections;-fdata-sections>")
        endif()
    endif()
endforeach()
if(MSVC)
    target_link_options(apex-relay PRIVATE "$<$<CONFIG:Release>:/OPT:REF>")
elseif(APPLE)
    target_link_options(apex-relay PRIVATE "$<$<CONFIG:Release>:LINKER:-dead_strip>")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_link_options(apex-relay PRIVATE "$<$<CONFIG:Release>:LINKER:--gc-sections>")
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(relay-simulate-times EXCLUDE_FROM_ALL tools/simulate_times.cpp)
    target_link_libraries(relay-simulate-times PRIVATE relay-simulation)
    add_executable(relay-tests tests/tests.cpp src/hud/vehicle_diagram.cpp)
    target_link_libraries(relay-tests PRIVATE relay-simulation)
    find_package(Threads REQUIRED)
    add_executable(relay-scene-efficiency-tests tests/scene_efficiency.cpp)
    target_compile_features(relay-scene-efficiency-tests PRIVATE cxx_std_20)
    target_include_directories(relay-scene-efficiency-tests PRIVATE
        "src" "apex-world/src" "apex-car-models/src" "${RACE_ENGINE}/include" "${RACE_ENGINE}/src")
    target_link_libraries(relay-scene-efficiency-tests PRIVATE Threads::Threads)
    add_dependencies(relay-tests relay-scene-efficiency-tests)
    add_test(NAME scene-efficiency COMMAND relay-scene-efficiency-tests)
    add_executable(relay-car-stats-tests apex-car-models/tests/car_stats.cpp)
    target_link_libraries(relay-car-stats-tests PRIVATE relay-vehicles)
    add_dependencies(relay-tests relay-car-stats-tests)
    add_test(NAME relay-car-stats COMMAND relay-car-stats-tests)
    add_executable(relay-expansions-tests tests/car_expansions.cpp)
    target_link_libraries(relay-expansions-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-expansions-tests)
    add_test(NAME relay-car-expansions COMMAND relay-expansions-tests)
    add_executable(relay-body-pack-tests tests/body_packs.cpp)
    target_link_libraries(relay-body-pack-tests PRIVATE relay-vehicles)
    add_dependencies(relay-tests relay-body-pack-tests)
    add_test(NAME relay-body-packs COMMAND relay-body-pack-tests "${CMAKE_CURRENT_SOURCE_DIR}/car-assets/assets/vehicles/body")
    add_executable(relay-condition-tests apex-car-models/tests/condition.cpp)
    target_link_libraries(relay-condition-tests PRIVATE relay-vehicles)
    add_dependencies(relay-tests relay-condition-tests)
    add_test(NAME relay-condition COMMAND relay-condition-tests)
    add_test(NAME relay-stats-prebuild COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_vehicle_stats.py")
    add_executable(relay-audio-tests tests/audio_tests.cpp)
    target_link_libraries(relay-audio-tests PRIVATE relay-simulation)
    add_executable(relay-driving-pipeline-tests tests/driving_pipeline.cpp)
    target_compile_features(relay-driving-pipeline-tests PRIVATE cxx_std_20)
    target_include_directories(relay-driving-pipeline-tests PRIVATE "${RACE_ENGINE}/include")
    target_link_libraries(relay-driving-pipeline-tests PRIVATE Threads::Threads)
    add_dependencies(relay-tests relay-driving-pipeline-tests)
    add_test(NAME driving-pipeline COMMAND relay-driving-pipeline-tests)
    add_executable(relay-inspection-tests tests/drive_inspection.cpp)
    target_compile_features(relay-inspection-tests PRIVATE cxx_std_20)
    target_include_directories(relay-inspection-tests PRIVATE "${RACE_ENGINE}/include")
    add_dependencies(relay-tests relay-inspection-tests)
    add_test(NAME benchmark-inspection COMMAND relay-inspection-tests)
    add_executable(relay-preview-tests tests/preview_stream.cpp)
    target_link_libraries(relay-preview-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-preview-tests)
    add_test(NAME relay-preview-stream COMMAND relay-preview-tests)
    set_tests_properties(relay-preview-stream PROPERTIES TIMEOUT 20)
    add_executable(relay-contact-tests tests/contact_damage.cpp)
    target_link_libraries(relay-contact-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-contact-tests)
    add_test(NAME relay-contact-damage COMMAND relay-contact-tests)
    add_executable(relay-road-feedback-tests tests/road_feedback.cpp)
    target_link_libraries(relay-road-feedback-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-road-feedback-tests)
    add_test(NAME relay-road-feedback COMMAND relay-road-feedback-tests)
    add_executable(relay-speed-signs-tests tests/speed_signs.cpp)
    target_link_libraries(relay-speed-signs-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-speed-signs-tests)
    add_test(NAME relay-speed-signs COMMAND relay-speed-signs-tests)
    add_executable(relay-tunnel-tests tests/tunnel_drive.cpp)
    target_link_libraries(relay-tunnel-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-tunnel-tests)
    add_test(NAME relay-tunnel-drive COMMAND relay-tunnel-tests)
    add_executable(relay-transit-tests tests/transit_routes.cpp)
    target_link_libraries(relay-transit-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-transit-tests)
    add_test(NAME relay-transit-routes COMMAND relay-transit-tests)

    add_executable(relay-glb-tests tests/glb_cars.cpp)
    target_link_libraries(relay-glb-tests PRIVATE relay-simulation)
    add_dependencies(relay-tests relay-glb-tests)
    add_test(NAME relay-glb-cars COMMAND relay-glb-tests "${APEX_GLB_BUILD}")
    add_test(NAME relay-build-python COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_build_python.py")
    add_test(NAME relay-glb-prebuild COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_glb_prebuild.py")
    add_test(NAME relay-loose-vehicles COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_loose_vehicles.py")
    if(WIN32)
        set_target_properties(relay-tests relay-expansions-tests relay-body-pack-tests relay-car-stats-tests relay-condition-tests relay-audio-tests relay-glb-tests relay-transit-tests relay-road-feedback-tests relay-speed-signs-tests relay-tunnel-tests relay-contact-tests relay-preview-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${relay_output}")
        add_dependencies(relay-body-pack-tests relay-runtime)
        add_dependencies(relay-expansions-tests relay-runtime)
        add_dependencies(relay-condition-tests relay-runtime)
        add_dependencies(relay-tests relay-runtime)
        add_dependencies(relay-audio-tests relay-runtime)
        add_dependencies(relay-contact-tests relay-runtime)
        add_dependencies(relay-road-feedback-tests relay-runtime)
        add_dependencies(relay-speed-signs-tests relay-runtime)
        add_dependencies(relay-tunnel-tests relay-runtime)
        add_dependencies(relay-preview-tests relay-runtime)
    endif()
    add_test(NAME relay-simulation COMMAND relay-tests)
    add_test(NAME relay-audio COMMAND relay-audio-tests)
    add_test(NAME relay-build-versions COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_build_versions.py" "${RACE_ENGINE}")
    add_test(NAME relay-route-profile-comparison COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_compare_route_profiles.py")
    add_test(NAME relay-drive-report COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_drive_report.py")
endif()
