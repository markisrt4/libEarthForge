// SPDX-License-Identifier: MIT
#include <iostream>
#include <osg/Plane>
#include <vector>

namespace {
template <class Vertex> int check_intersections(const char* precision) {
    const osg::Plane plane(0, 0, 1, 0);
    const Vertex above(0, 0, 1), below(0, 0, -1), on(1, 0, 0);
    int failures = 0;
    const auto check = [&](const char* name, const std::vector<Vertex>& vertices, int expected) {
        const int actual = plane.intersect(vertices);
        if (actual != expected) {
            std::cerr << precision << ' ' << name << " expected " << expected << ", got " << actual
                      << '\n';
            ++failures;
        }
    };
    check("empty", {}, -1);
    check("above", {above}, 1);
    check("below", {below}, -1);
    check("crossing", {above, below}, 0);
    // OSG 3.6.5 classifies a wholly coplanar list as outside.
    check("coplanar", {on, Vertex(0, 1, 0)}, -1);
    check("coplanar and above", {on, above}, 1);
    check("coplanar and below", {below, on}, -1);
    check("coplanar and crossing", {below, on, above}, 0);
    return failures;
}
} // namespace

int main() {
    const int float_failures = check_intersections<osg::Vec3f>("Vec3f");
    const int double_failures = check_intersections<osg::Vec3d>("Vec3d");
    if (float_failures + double_failures != 0)
        return 1;
    std::cout << "PASS osg::Plane vertex lists (Vec3f and Vec3d)\n";
}
