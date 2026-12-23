# SPDX-License-Identifier: MIT
find_package(Threads REQUIRED)
add_executable(atomic_probe "${CMAKE_CURRENT_LIST_DIR}/atomic.cpp")
target_compile_features(atomic_probe PRIVATE cxx_std_20)
target_include_directories(atomic_probe PRIVATE ${OPENSCENEGRAPH_INCLUDE_DIRS})
target_link_libraries(atomic_probe PRIVATE ${OPENSCENEGRAPH_LIBRARIES} Threads::Threads)
