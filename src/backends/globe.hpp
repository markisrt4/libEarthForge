#pragma once
#include "earthforge/backends/native.hpp"
#include <osg/Group>

namespace earthforge::detail {
using Project = osg::Vec3d (*)(GeographicPoint, double height_m);
std::unique_ptr<RendererIf> globe(CreditSink, osg::ref_ptr<osg::Node>, Project);
}
