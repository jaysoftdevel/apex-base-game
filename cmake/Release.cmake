# Keep compiled packs separated by build configuration.
set(RELAY_PACK_ROOT "${CMAKE_BINARY_DIR}/packs/$<CONFIG>")
set(RELAY_PACK_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/tools/package_runtime.py")
set(RELAY_ASSET_CHECK "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_assets.py")

function(relay_pack component assets)
    if(component STREQUAL "vehicle")
        set(filename "relay-vehicles.pak")
    else()
        set(filename "relay-${component}.pak")
    endif()
    # The inventory is also a dependency, so removals invalidate the correct pack.
    file(GLOB_RECURSE inputs LIST_DIRECTORIES false CONFIGURE_DEPENDS "${assets}/*")
    list(APPEND inputs ${ARGN})
    set(inventory "${CMAKE_CURRENT_BINARY_DIR}/${component}-assets.txt")
    file(GENERATE OUTPUT "${inventory}" CONTENT "${inputs}\n")
    set(cooker_command)
    set(cooker_dependency)
    if(component STREQUAL "world")
        set(cooker_command --cooker "$<TARGET_FILE:jsd-cook-materials>")
        set(cooker_dependency jsd-cook-materials)
    endif()
    set(output "${RELAY_PACK_ROOT}/${filename}")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${JSD_GUARD_PYTHON}" -B "${RELAY_PACK_TOOL}" pack
            "${component}" --out "${output}" ${cooker_command}
        DEPENDS ${inputs} "${inventory}" "${RELAY_PACK_TOOL}" "${RELAY_ASSET_CHECK}" ${cooker_dependency}
        VERBATIM)
    add_custom_target(relay-${component}-pack DEPENDS "${output}")
endfunction()

function(relay_configure_release)
    if(WIN32)
        set(runtime_platform windows-x64)
    elseif(JSD_HEADLESS_ONLY)
        set(runtime_platform linux-x86_64-headless)
    else()
        set(runtime_platform linux-x86_64)
    endif()
    set(runtime_arguments)
    if(MSVC)
        # Discover the redistributable Release runtime for the selected toolset.
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
        include(InstallRequiredSystemLibraries)
        foreach(runtime IN LISTS CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
            if(runtime MATCHES "[.]dll$")
                list(APPEND runtime_arguments --runtime-dll "${runtime}")
            endif()
        endforeach()
    endif()
    set(release_root "${CMAKE_BINARY_DIR}/release/$<CONFIG>")
    set(release_archive "${release_root}/apex-relay-v${PROJECT_VERSION}-${runtime_platform}.zip")
    add_custom_target(relay-release
        COMMAND "${JSD_GUARD_PYTHON}" -B "${RELAY_PACK_TOOL}" release
            --game "$<TARGET_FILE:apex-relay>" --sdl "$<TARGET_FILE:SDL2::SDL2>"
            --engine "${RACE_ENGINE}" --packs "${RELAY_PACK_ROOT}" --out "${release_archive}"
            --configuration "$<CONFIG>" --platform "${runtime_platform}" ${runtime_arguments}
        DEPENDS apex-relay relay-world-pack relay-vehicle-pack relay-game-pack
        VERBATIM)
endfunction()
