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
find_package(EarthForge CONFIG REQUIRED COMPONENTS Geography EarthForge)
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

        def configure(name, override=None, error=None):
            out = root / name
            command = [cmake, "-S", root, "-B", out, f"-DEarthForge_DIR={prefix / package}",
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

        configure("original")
        configure("moved", moved)
        configure("missing", root / "absent", "Required MathForge SDK missing")
        with (moved / "include/mathforge/core/angles.hpp").open("a") as header:
            header.write("\n")
        configure("modified", moved, "MathForge SDK file changed")
        with (moved / "manifest.json").open("a") as manifest:
            manifest.write("\n")
        configure("manifest", moved, "MathForge SDK manifest changed")


if __name__ == "__main__":
    main()
