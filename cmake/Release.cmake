# Keep compiled packs separated by build configuration.
set(RELAY_PACK_ROOT "${CMAKE_BINARY_DIR}/packs/$<CONFIG>")
set(RELAY_PACK_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/tools/package_runtime.py")
set(RELAY_ASSET_CHECK "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_assets.py")

function(relay_compile_facades materials)
    if(CMAKE_CROSSCOMPILING)
        return()
    endif()
    # Loose assets and world packs consume the same native BC7/BC5 output.
    file(GLOB facade_inputs CONFIGURE_DEPENDS "${materials}/facade-hd-*.png" "${materials}/facade-urban-*.png"
        "${materials}/facade-core-*.png" "${materials}/facade-quay-*.png" "${materials}/room-*.png")
    set(cache "${CMAKE_BINARY_DIR}/compiled-facades/$<CONFIG>")
    set(outputs)
    foreach(facade IN LISTS facade_inputs)
        get_filename_component(name "${facade}" NAME_WE)
        # A changed pane or room should rebuild only its own chain. Publish
        # complete files so an interrupted cook cannot leave a partial mip.
        add_custom_command(OUTPUT "${cache}/${name}.mip"
            COMMAND "$<TARGET_FILE:jsd-cook-materials>" "${facade}" "${cache}/pending" --compact-facades
            COMMAND "${CMAKE_COMMAND}" -E rename "${cache}/pending/${name}.mip" "${cache}/${name}.mip"
            DEPENDS jsd-cook-materials "${facade}"
            VERBATIM)
        list(APPEND outputs "${cache}/${name}.mip")
    endforeach()
    if(NOT outputs)
        return()
    endif()
    add_custom_target(relay-facades DEPENDS ${outputs})
    set_target_properties(relay-facades PROPERTIES RELAY_CACHE_DIRECTORY "${cache}" RELAY_COMPILED_OUTPUTS "${outputs}")
endfunction()

function(relay_pack component assets)
    if(component STREQUAL "vehicle")
        set(filename "relay-vehicles.pak")
    else()
        set(filename "relay-${component}.pak")
    endif()
    # The inventory is also a dependency, so removals invalidate the correct pack.
    if(component STREQUAL "vehicle")
        file(GLOB_RECURSE inputs LIST_DIRECTORIES false CONFIGURE_DEPENDS
            "${assets}/audio/*.wav" "${assets}/audio/profile.txt")
        # The body pack inventory is independent of the vehicle source cooker.
        # Rebuild the release pack after a panel change, addition or removal.
        file(GLOB body_kits LIST_DIRECTORIES false CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/car-assets/assets/vehicles/body/*.glb")
        list(APPEND inputs ${glb_runtime} ${body_kits})
    else()
        file(GLOB_RECURSE inputs LIST_DIRECTORIES false CONFIGURE_DEPENDS "${assets}/*")
    endif()
    list(APPEND inputs ${ARGN})
    set(inventory "${CMAKE_CURRENT_BINARY_DIR}/${component}-assets.txt")
    file(GENERATE OUTPUT "${inventory}" CONTENT "${inputs}\n")
    set(cooker_command)
    set(cooker_dependency)
    if(component STREQUAL "vehicle")
        set(cooker_command --glb-cars "${APEX_GLB_BUILD}")
    elseif(component STREQUAL "world")
        set(cooker_command --cooker "$<TARGET_FILE:jsd-cook-materials>")
        set(cooker_dependency jsd-cook-materials)
        if(TARGET relay-facades)
            get_target_property(facade_cache relay-facades RELAY_CACHE_DIRECTORY)
            get_target_property(facade_outputs relay-facades RELAY_COMPILED_OUTPUTS)
            list(APPEND cooker_command --compiled-facades "${facade_cache}")
            list(APPEND cooker_dependency relay-facades ${facade_outputs})
        endif()
    endif()
    set(output "${RELAY_PACK_ROOT}/${filename}")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B "${RELAY_PACK_TOOL}" pack
            "${component}" --out "${output}" ${cooker_command}
        DEPENDS ${inputs} "${inventory}" "${RELAY_PACK_TOOL}" "${RELAY_ASSET_CHECK}" ${cooker_dependency}
        VERBATIM)
    add_custom_target(relay-${component}-pack DEPENDS "${output}")
endfunction()

function(relay_configure_release)
    if(JSD_NATIVE_D3D11)
        set(runtime_platform windows-x64-dx11)
    elseif(WIN32)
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
        COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B "${RELAY_PACK_TOOL}" release
            --game "$<TARGET_FILE:apex-relay>" --sdl "$<TARGET_FILE:SDL2::SDL2>"
            --engine "${RACE_ENGINE}" --packs "${RELAY_PACK_ROOT}" --out "${release_archive}"
            --configuration "$<CONFIG>" --platform "${runtime_platform}" ${runtime_arguments}
        DEPENDS apex-relay relay-world-pack relay-vehicle-pack relay-game-pack
        VERBATIM)
endfunction()
