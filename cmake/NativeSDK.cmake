# Descriptors contain paths only. Do not execute scripts from an SDK directory.
set(_sdk_root "$ENV{EARTHFORGE_SDK_ROOT}")
if(NOT _sdk_root)
  set(_sdk_root "${CMAKE_CURRENT_SOURCE_DIR}/.sdk")
endif()
get_filename_component(_sdk_root "${_sdk_root}" ABSOLUTE)
function(earthforge_paths backend count result)
  set(file "${_sdk_root}/${backend}.paths")
  if(NOT EXISTS "${file}")
    set(${result} "" PARENT_SCOPE)
    return()
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
  file(STRINGS "${file}" paths)
  list(LENGTH paths length)
  if(NOT length EQUAL count)
    message(FATAL_ERROR "Invalid SDK descriptor. Run scripts/install_${backend}.sh")
  endif()
  foreach(path IN LISTS paths)
    if(NOT IS_ABSOLUTE "${path}" OR NOT IS_DIRECTORY "${path}")
      message(FATAL_ERROR "Stale SDK path. Run scripts/install_${backend}.sh")
    endif()
  endforeach()
  set(${result} "${paths}" PARENT_SCOPE)
endfunction()

# Source and link layout adapted from OpenRoadCode apps/map_renderer (MIT).
function(earthforge_maplibre_sdk)
  earthforge_paths(maplibre 2 paths)
  if(NOT paths)
    message(FATAL_ERROR "Run scripts/install_maplibre.sh or provide EARTHFORGE_MAPLIBRE_CONFIG")
  endif()
  list(GET paths 0 source)
  list(GET paths 1 build)
  add_library(mbgl-core INTERFACE IMPORTED GLOBAL)
  foreach(dir IN ITEMS include src platform/default/include vendor/unordered_dense/include
      vendor/maplibre-native-base/include vendor/maplibre-native-base/deps/geometry.hpp/include
      vendor/maplibre-native-base/deps/geojson.hpp/include vendor/maplibre-native-base/deps/variant/include
      vendor/maplibre-native-base/deps/cheap-ruler-cpp/include vendor/rapidjson/include vendor/sqlite/include)
    target_include_directories(mbgl-core SYSTEM INTERFACE "${source}/${dir}")
  endforeach()
  target_compile_definitions(mbgl-core INTERFACE EGL_NO_X11 MBGL_WITH_EGL=1 MESA_EGL_NO_X11_HEADERS
    MLN_RENDER_BACKEND_OPENGL=1 MLN_USE_UNORDERED_DENSE=1 MLN_WITH_WAYLAND=1
    RAPIDJSON_HAS_STDSTRING=1 WL_EGL_PLATFORM)
  foreach(archive IN ITEMS libmbgl-core.a libmbgl-vendor-parsedate.a
      vendor/maplibre-tile-spec/cpp/libmlt-cpp.a vendor/maplibre-tile-spec/cpp/libfastpfor-lib.a
      libmbgl-vendor-csscolorparser.a libmbgl-harfbuzz.a libmbgl-freetype.a
      libmbgl-vendor-nunicode.a libmbgl-vendor-sqlite.a)
    if(NOT EXISTS "${build}/${archive}")
      message(FATAL_ERROR "Missing ${archive}. Run scripts/install_maplibre.sh")
    endif()
    target_link_libraries(mbgl-core INTERFACE "${build}/${archive}")
  endforeach()
  target_link_libraries(mbgl-core INTERFACE EGL GLESv2 curl jpeg uv pthread dl rt webp
    icuuc icudata icui18n png z GLX OpenGL)
endfunction()

function(earthforge_osgearth_sdk)
  earthforge_paths(osgearth 1 paths)
  if(paths)
    find_library(osgearth_library osgEarth PATHS "${paths}/lib" "${paths}/lib64"
      "${paths}/lib/${CMAKE_LIBRARY_ARCHITECTURE}" NO_DEFAULT_PATH REQUIRED)
    add_library(osgEarth::osgEarth SHARED IMPORTED GLOBAL)
    set_target_properties(osgEarth::osgEarth PROPERTIES IMPORTED_LOCATION "${osgearth_library}"
      INTERFACE_INCLUDE_DIRECTORIES "${paths}/include")
    unset(osgearth_library CACHE)
  else()
    find_package(osgEarth CONFIG REQUIRED)
  endif()
endfunction()

function(earthforge_cesium_sdk)
  earthforge_paths(cesium 2 paths)
  if(paths)
    list(GET paths 0 prefix)
    list(GET paths 1 deps)
    list(PREPEND CMAKE_PREFIX_PATH "${prefix}" "${deps}" "${deps}/share" "${deps}/share/s2")
    set(cesium-native_DIR "${prefix}/share/cesium-native/cmake")
  endif()
  find_package(cesium-native CONFIG REQUIRED)
endfunction()
