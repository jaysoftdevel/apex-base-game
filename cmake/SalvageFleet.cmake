# VehicleImport has already cooked and validated the active fleet. Keep the
# small, paintable scenery meshes in relay-world without a link back to traffic.
set(salvage_driver "${CMAKE_SOURCE_DIR}/tools/bake_salvage_fleet.py")
set(salvage_source "${CMAKE_BINARY_DIR}/salvage/fleet.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${salvage_driver}" "${CMAKE_SOURCE_DIR}/tools/salvage_mesh.py")
execute_process(COMMAND "${JSD_GUARD_PYTHON}" ${APEX_PYTHON_ISOLATION} -B
    "${salvage_driver}" "${APEX_GLB_BUILD}" "${salvage_source}"
    RESULT_VARIABLE salvage_result)
if(NOT "${salvage_result}" STREQUAL "0")
    message(FATAL_ERROR "Salvage fleet generation failed (${salvage_result}). See the vehicle diagnostics above.")
endif()
target_sources(relay-world PRIVATE "${salvage_source}")
target_compile_definitions(relay-world PRIVATE APEX_SALVAGE_FLEET=1)
file(GLOB salvage_generated CONFIGURE_DEPENDS "${salvage_source}")
