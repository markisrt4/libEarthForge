# Configuration snapshot. Do not infer a release revision from a version number.
set(revision unknown)
set(dirty null)
find_package(Git QUIET)
if(Git_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
  execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --verify HEAD
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE head
    OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE git_status)
  if(git_status STREQUAL "0")
    set(revision "${head}")
    execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=normal
      WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE changes RESULT_VARIABLE git_status)
    if(git_status STREQUAL "0")
      if(changes STREQUAL "")
        set(dirty false)
      else()
        set(dirty true)
      endif()
    endif()
  endif()
endif()

set(EARTHFORGE_PACKAGE_COMPONENTS "")
foreach(target IN LISTS earthforge_exports)
  get_target_property(component ${target} EXPORT_NAME)
  list(APPEND EARTHFORGE_PACKAGE_COMPONENTS "${component}")
endforeach()
list(JOIN EARTHFORGE_PACKAGE_COMPONENTS "\", \"" components)
set(receipts "{}")
string(JSON receipts SET "${receipts}" mathforge "\"${EARTHFORGE_MATHFORGE_MANIFEST_SHA}\"")
foreach(backend IN ITEMS maplibre openscenegraph osgearth cesium)
  get_property(digest GLOBAL PROPERTY EARTHFORGE_RECEIPT_${backend})
  if(digest)
    string(JSON receipts SET "${receipts}" "${backend}" "\"${digest}\"")
  endif()
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/provenance-$<CONFIG>.json" CONTENT "{
  \"version\": \"${PROJECT_VERSION}\",
  \"revision\": \"${revision}\",
  \"dirty\": ${dirty},
  \"components\": [\"${components}\"],
  \"compiler\": \"${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\",
  \"architecture\": \"${CMAKE_SYSTEM_PROCESSOR}\",
  \"configuration\": \"$<CONFIG>\",
  \"cpu_profile\": \"${EARTHFORGE_CPU_PROFILE}\",
  \"sdk_manifest_sha256\": ${receipts}
}
")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/provenance-$<CONFIG>.json"
  DESTINATION "${package_dir}" RENAME EarthForgeProvenance.json COMPONENT Development)
