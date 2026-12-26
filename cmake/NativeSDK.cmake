# Capture the profile at configure time; build-time verification must not drift.
if(NOT DEFINED EARTHFORGE_CPU_PROFILE)
  set(EARTHFORGE_CPU_PROFILE "$ENV{EARTHFORGE_CPU_PROFILE}" CACHE STRING "Native CPU profile")
endif()
if(EARTHFORGE_CPU_PROFILE STREQUAL "")
  set(EARTHFORGE_CPU_PROFILE "portable" CACHE STRING "Native CPU profile" FORCE)
endif()
if(NOT EARTHFORGE_CPU_PROFILE MATCHES "^(portable|arm64-lse)$")
  message(FATAL_ERROR "Unknown EarthForge CPU profile")
endif()
if(EARTHFORGE_CPU_PROFILE STREQUAL "arm64-lse")
  find_program(cpu_python NAMES python3 REQUIRED)
  execute_process(COMMAND "${cpu_python}" -I "${CMAKE_CURRENT_LIST_DIR}/../scripts/sdk.py"
    --doctor --profile arm64-lse RESULT_VARIABLE cpu_status OUTPUT_QUIET)
  if(NOT cpu_status STREQUAL "0" OR CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "LSE profile requires a supported native ARM64 host")
  endif()
  add_compile_options(-march=armv8-a+lse)
endif()

# Verify the complete payload before loading vendor CMake or exposing headers.
function(earthforge_paths backend count result)
  if(PROJECT_NAME STREQUAL "EarthForgeSDKProbe" AND DEFINED ENV{EARTHFORGE_NATIVE}
      AND DEFINED ENV{EARTHFORGE_TERMUX_PROBE} AND backend STREQUAL "maplibre")
    set(${result} "$ENV{EARTHFORGE_TERMUX_PROBE}/source;$ENV{EARTHFORGE_TERMUX_PROBE}/lib" PARENT_SCOPE)
    return()
  endif()
  find_program(sdk_python NAMES python3 REQUIRED)
  set(driver "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../scripts/sdk.py")
  set(action --paths)
  if(PROJECT_NAME STREQUAL "EarthForgeSDKProbe" AND "$ENV{FORGE_BUILD_STAGE}" STREQUAL "/out")
    set(action --probe)
  endif()
  string(TOUPPER "${CMAKE_BUILD_TYPE}" configuration)
  set(flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${configuration}}")
  execute_process(COMMAND "${sdk_python}" -I "${driver}" "--${backend}" --profile "${EARTHFORGE_CPU_PROFILE}" ${action}
    --compiler "${CMAKE_CXX_COMPILER}" "--flags=${flags}"
    RESULT_VARIABLE status OUTPUT_VARIABLE paths OUTPUT_STRIP_TRAILING_WHITESPACE)
  list(LENGTH paths length)
  if(NOT status STREQUAL "0" OR NOT length EQUAL count)
    message(FATAL_ERROR "Verified ${backend} SDK required. Run scripts/earthforge-sdk --${backend}")
  endif()
  list(GET paths 0 first)
  get_filename_component(folder "${first}" DIRECTORY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${folder}/manifest.json" "${driver}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../dependencies.env")
  if(action STREQUAL "--paths")
    get_filename_component(store "${folder}" DIRECTORY)
    file(SHA256 "${folder}/manifest.json" configured_digest)
    set_property(GLOBAL PROPERTY EARTHFORGE_RECEIPT_${backend} "${configured_digest}")
    add_custom_target(earthforge_verify_${backend}
      COMMAND "${CMAKE_COMMAND}" -E env "EARTHFORGE_SDK_ROOT=${store}"
        "EARTHFORGE_NATIVE=$ENV{EARTHFORGE_NATIVE}"
        "${sdk_python}" -I "${driver}" "--${backend}" --profile "${EARTHFORGE_CPU_PROFILE}" --verify --sha256 "${configured_digest}"
        --compiler "${CMAKE_CXX_COMPILER}" "--flags=${flags}"
      VERBATIM)
  endif()
  set(${result} "${paths}" PARENT_SCOPE)
endfunction()

# Source and link layout adapted from OpenRoadCode apps/map_renderer (MIT).
function(earthforge_maplibre_sdk)
  earthforge_paths(maplibre 2 paths)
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
      vendor/maplibre-tile-spec/cpp/libmlt-cpp.a
      libmbgl-vendor-csscolorparser.a libmbgl-harfbuzz.a libmbgl-freetype.a
      libmbgl-vendor-nunicode.a libmbgl-vendor-sqlite.a)
    if(NOT EXISTS "${build}/${archive}")
      message(FATAL_ERROR "Missing ${archive}. Run scripts/install-maplibre.sh")
    endif()
    target_link_libraries(mbgl-core INTERFACE "${build}/${archive}")
  endforeach()
  if(DEFINED ENV{TERMUX_VERSION} OR "$ENV{PREFIX}" MATCHES "/com.termux/files/usr$")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(termux_graphics REQUIRED IMPORTED_TARGET egl glesv2 gl libcurl libuv
      libjpeg libwebp icu-uc icu-i18n libpng zlib)
    target_link_libraries(mbgl-core INTERFACE PkgConfig::termux_graphics dl m)
  else()
    target_link_libraries(mbgl-core INTERFACE EGL GLESv2 curl jpeg uv pthread dl rt webp
      icuuc icudata icui18n png z GLX OpenGL)
  endif()
endfunction()

function(earthforge_osgearth_sdk)
  earthforge_paths(osgearth 1 paths)
  if(paths)
    if(EXISTS "${paths}/../OpenThreads.Config")
      file(SHA256 "${paths}/../OpenThreads.Config" expected_atomic)
      file(SHA256 "${OPENTHREADS_INCLUDE_DIR}/OpenThreads/Config" actual_atomic)
      if(NOT expected_atomic STREQUAL actual_atomic)
        message(FATAL_ERROR "Distribution OpenThreads configuration differs from osgEarth SDK")
      endif()
    endif()
    unset(osgearth_library CACHE)
    find_library(osgearth_library osgEarth PATHS "${paths}/lib" "${paths}/lib64"
      "${paths}/lib/${CMAKE_LIBRARY_ARCHITECTURE}" NO_DEFAULT_PATH REQUIRED)
    add_library(osgEarth::osgEarth SHARED IMPORTED GLOBAL)
    set_target_properties(osgEarth::osgEarth PROPERTIES IMPORTED_LOCATION "${osgearth_library}"
      INTERFACE_INCLUDE_DIRECTORIES "${paths}/include")
    unset(osgearth_library CACHE)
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
  find_package(cesium-native CONFIG REQUIRED NO_DEFAULT_PATH PATHS "${cesium-native_DIR}")
endfunction()

# Pin both configurations so FindOpenSceneGraph cannot mix system and SDK components.
function(earthforge_select_osg prefix)
  foreach(component osg osgDB osgViewer osgUtil osgText osgGA osgManipulator osgShadow osgSim OpenThreads)
    string(TOUPPER "${component}" key)
    set(library "${prefix}/lib/lib${component}.so")
    if(NOT EXISTS "${library}")
      message(FATAL_ERROR "Missing verified component ${library}")
    endif()
    set(${key}_INCLUDE_DIR "${prefix}/include" PARENT_SCOPE)
    foreach(suffix "" _RELEASE _DEBUG)
      set(${key}_LIBRARY${suffix} "${library}" PARENT_SCOPE)
    endforeach()
  endforeach()
endfunction()
