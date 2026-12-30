# SPDX-License-Identifier: MIT
"""Exercise installed static exports and verify relocation without touching the SDK."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    cmake, build, package, sdk, compiler, flags, linker = sys.argv[1:]
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR") or None) as temporary:
        root = Path(temporary).resolve()
        prefix = root / "install"
        subprocess.run([cmake, "--install", build, "--prefix", prefix], check=True)
        moved = root / "relocated sdk"
        shutil.copytree(sdk, moved)
        (root / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.20)
project(consumer LANGUAGES CXX)
find_package(EarthForge CONFIG REQUIRED COMPONENTS Geography EarthForge
  PATHS "${EarthForge_DIR}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)

# Check actual imports independently of the package's own SDK selection.
function(require_under root path)
  file(REAL_PATH "${root}" base)
  file(REAL_PATH "${path}" resolved)
  cmake_path(IS_PREFIX base "${resolved}" NORMALIZE inside)
  if(NOT inside OR NOT EXISTS "${resolved}")
    message(FATAL_ERROR "Expected ${path} under ${base}")
  endif()
endfunction()

function(check_import root target)
  get_target_property(configs ${target} IMPORTED_CONFIGURATIONS)
  foreach(config IN LISTS configs)
    get_target_property(archive ${target} IMPORTED_LOCATION_${config})
    require_under("${root}" "${archive}")
  endforeach()
  get_property(headers TARGET ${target} PROPERTY INTERFACE_INCLUDE_DIRECTORIES)
  foreach(directory IN LISTS headers)
    require_under("${root}" "${directory}")
  endforeach()
endfunction()

require_under("${EXPECTED_EARTHFORGE}" "${EarthForge_CONFIG}")
foreach(component IN ITEMS EarthForge Geography)
  check_import("${EXPECTED_EARTHFORGE}" EarthForge::${component})
endforeach()
foreach(component IN ITEMS Core Geometry Geodesy Statistics)
  check_import("${EXPECTED_MATHFORGE}" MathForge::${component})
endforeach()

add_executable(motion motion.cpp)
target_link_libraries(motion PRIVATE EarthForge::EarthForge)
add_executable(geography geography.cpp)
target_link_libraries(geography PRIVATE EarthForge::Geography)
add_custom_target(run_consumers
  COMMAND motion
  COMMAND geography
  DEPENDS motion geography
  VERBATIM)
""")
        (root / "motion.cpp").write_text("""
#include <earthforge/scene/vehicle_motion.hpp>
int main() { return earthforge::native_motion_math().distance_m({}, {}) != 0; }
""")
        (root / "geography.cpp").write_text("""
#include <earthforge/geography/feature_model.hpp>
int main() { return !earthforge::valid_point({}); }
""")

        def configure(name, install, override=None, error=None):
            out = root / name
            command = [cmake, "-S", root, "-B", out, f"-DEarthForge_DIR={install / package}",
                       f"-DEXPECTED_EARTHFORGE={install}", f"-DEXPECTED_MATHFORGE={override or sdk}",
                       f"-DCMAKE_CXX_COMPILER={compiler}", f"-DCMAKE_CXX_FLAGS={flags}",
                       f"-DCMAKE_EXE_LINKER_FLAGS={linker}"]
            if override:
                command.append(f"-DEarthForge_MathForge_ROOT={override}")
            result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    text=True)
            if error:
                if not result.returncode or error not in result.stdout:
                    raise RuntimeError(result.stdout)
            elif result.returncode:
                raise RuntimeError(result.stdout)
            else:
                subprocess.run([cmake, "--build", out, "--target", "run_consumers"], check=True)

        configure("original", prefix)
        configure("moved", prefix, moved)
        relocated = prefix.rename(root / "relocated EarthForge")
        configure("both-moved", relocated, moved)
        configure("missing", relocated, root / "absent", "Required MathForge SDK missing")
        with (moved / "include/mathforge/core/angles.hpp").open("a") as header:
            header.write("\n")
        configure("modified", relocated, moved, "MathForge SDK file changed")
        with (moved / "manifest.json").open("a") as manifest:
            manifest.write("\n")
        configure("manifest", relocated, moved, "MathForge SDK manifest changed")


if __name__ == "__main__":
    main()
