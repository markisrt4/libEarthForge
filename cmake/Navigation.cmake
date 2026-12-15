# Prefer an explicit interpreter, an explicitly selected venv, then the local environment.
if(NOT Python3_EXECUTABLE)
  if(DEFINED ENV{EARTHFORGE_VENV} AND NOT "$ENV{EARTHFORGE_VENV}" STREQUAL "")
    set(Python3_EXECUTABLE "$ENV{EARTHFORGE_VENV}/bin/python")
  elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.venv/bin/python")
    set(Python3_EXECUTABLE "${CMAKE_CURRENT_SOURCE_DIR}/.venv/bin/python")
  elseif(DEFINED ENV{VIRTUAL_ENV})
    set(Python3_EXECUTABLE "$ENV{VIRTUAL_ENV}/bin/python")
  endif()
endif()
if(Python3_EXECUTABLE)
  get_filename_component(Python3_EXECUTABLE "${Python3_EXECUTABLE}" ABSOLUTE)
endif()
find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter Development)
execute_process(COMMAND "${Python3_EXECUTABLE}" -I -c
  "import pybind11; from navigationforge.geospatial import AltitudeReference, GeoPoint, EARTH_RADIUS_M, distance_m, destination; from navigationforge.camera import cockpit_pose, chase_pose, orbit_pose; from navigationforge.orientation import Quaternion; print(pybind11.get_cmake_dir())"
  RESULT_VARIABLE nav_result OUTPUT_VARIABLE nav_pybind_dir ERROR_VARIABLE nav_error
  OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT nav_result EQUAL 0 OR NOT IS_DIRECTORY "${nav_pybind_dir}")
  message(FATAL_ERROR "Navigation imports failed for ${Python3_EXECUTABLE}. Run scripts/setup_venv.sh and select Python3_EXECUTABLE.\n${nav_error}")
endif()
set(PYBIND11_FINDPYTHON ON)
set(pybind11_DIR "${nav_pybind_dir}")
find_package(pybind11 CONFIG REQUIRED)
