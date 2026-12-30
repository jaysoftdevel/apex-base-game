# Prepare the same interpreter for direct CMake, IDEs, and both build launchers.
include_guard(GLOBAL)
get_filename_component(_relay_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_relay_bootstrap "${_relay_root}/tools/build_python.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_relay_bootstrap}" "${_relay_root}/requirements-build.txt"
    "${_relay_root}/build/.venv/.apex-ready.json")
if(APEX_BOOTSTRAP_PYTHON AND EXISTS "${APEX_BOOTSTRAP_PYTHON}")
    set(_relay_host "${APEX_BOOTSTRAP_PYTHON}")
else()
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(_relay_host "${Python3_EXECUTABLE}")
endif()

# Avoid round-tripping Windows paths through the console code page.
if(CMAKE_HOST_WIN32)
    set(_relay_python "${_relay_root}/build/.venv/Scripts/python.exe")
else()
    set(_relay_python "${_relay_root}/build/.venv/bin/python")
endif()
execute_process(COMMAND "${_relay_host}" -I -B "${_relay_bootstrap}"
    RESULT_VARIABLE _relay_result OUTPUT_QUIET)
if(NOT "${_relay_result}" STREQUAL "0" OR NOT EXISTS "${_relay_python}")
    message(FATAL_ERROR "Could not prepare build/.venv. See the Python or pip error above.")
endif()
set(APEX_PYTHON_ISOLATION -E -s)
set(JSD_GUARD_PYTHON "${_relay_python}" CACHE FILEPATH "Apex build Python" FORCE)
set(JSD_GUARD_PYTHON "${_relay_python}")
set(Python3_EXECUTABLE "${_relay_python}")
message(STATUS "Apex build Python: ${_relay_python}")
