# The C++ fleet size is a compile-time constant. Finish the GLB batch at
# configure time, before generating build rules or compiling any target.
# Override obsolete 0.1.49 cache entries. Never union this folder with the old
# sample directory, previous build outputs or a hard-coded asset roster.
unset(APEX_CAR_INPUT CACHE)
set(APEX_CAR_INPUT "${CMAKE_SOURCE_DIR}/car-assets/assets/vehicles")
set(APEX_GLB_BUILD "${CMAKE_BINARY_DIR}/glb-cars")
set(glb_registry "${CMAKE_SOURCE_DIR}/car-assets/glb-slots.json")
set(glb_driver "${CMAKE_SOURCE_DIR}/tools/prebuild_cars.py")
set(glb_checklist "${CMAKE_SOURCE_DIR}/tools/vehicle_checklist.py")
set(glb_converter "${CMAKE_SOURCE_DIR}/tools/glb_vehicle.py")
# Watch every role recursively, including sidecars and multipart ZIPs.
file(GLOB_RECURSE glb_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/car-assets/assets/NPC-vehicles/*.[gG][lL][bB]"
    "${CMAKE_SOURCE_DIR}/car-assets/assets/NPC-vehicles/*.[jJ][sS][oO][nN]"
    "${CMAKE_SOURCE_DIR}/car-assets/assets/NPC-vehicles/*.[zZ][iI][pP]"
    "${CMAKE_SOURCE_DIR}/car-assets/assets/NPC-vehicles/*.[zZ][iI][pP].[0-9][0-9][0-9]"
    "${APEX_CAR_INPUT}/*.[gG][lL][bB]" "${APEX_CAR_INPUT}/*.[jJ][sS][oO][nN]"
    "${APEX_CAR_INPUT}/*.[zZ][iI][pP]" "${APEX_CAR_INPUT}/*.[zZ][iI][pP].[0-9][0-9][0-9]")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${glb_driver}" "${glb_converter}" "${glb_checklist}" "${CMAKE_SOURCE_DIR}/tools/check_assets.py"
    "${CMAKE_SOURCE_DIR}/tools/vehicle_inputs.py" "${CMAKE_SOURCE_DIR}/tools/zip_vehicles.py" ${glb_sources})
if(NOT JSD_GUARD_PYTHON)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(JSD_GUARD_PYTHON "${Python3_EXECUTABLE}")
endif()
execute_process(COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B "${glb_driver}"
    --input "${APEX_CAR_INPUT}" --output "${APEX_GLB_BUILD}" --registry "${glb_registry}"
    RESULT_VARIABLE glb_result)
# Reporting must run on failed imports too. Keep it out of the cook fingerprint.
execute_process(COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B "${glb_checklist}"
    "${APEX_GLB_BUILD}/vehicle-report.json" --result "${glb_result}"
    RESULT_VARIABLE checklist_result)
if(NOT "${checklist_result}" STREQUAL "0")
    message(WARNING "GLB-MODEL-FIXES.md was not refreshed. Check the build report below.")
endif()
if(NOT "${glb_result}" STREQUAL "0")
    message(FATAL_ERROR "Vehicle import failed (${glb_result}). See the diagnostics above and ${APEX_GLB_BUILD}/vehicle-report.txt")
endif()
if(EXISTS "${glb_registry}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${glb_registry}")
endif()
# A removed output triggers another configure, including in IDE builds.
file(GLOB glb_runtime CONFIGURE_DEPENDS "${APEX_GLB_BUILD}/vehicles/*.glb"
    "${APEX_GLB_BUILD}/include/apex_glb_catalog.hpp" "${APEX_GLB_BUILD}/manifest.json")
include_directories("${APEX_GLB_BUILD}/include")
