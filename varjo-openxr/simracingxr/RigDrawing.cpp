#include "RigDrawing.hpp"

srxr::detection::Pose toRigPose(const XrPosef& pose)
{
    return {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w}, {pose.position.x, pose.position.y, pose.position.z}};
}

XrPosef toXrPose(const srxr::detection::Pose& pose)
{
    return {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w}, {pose.position.x, pose.position.y, pose.position.z}};
}

RigConfig rigDrawing(const srxr::config::ActiveMasks& masks)
{
    RigConfig out;
    for (const srxr::config::ActiveMask& mask : masks.masks) {
        MaskPrimitive p;
        switch (mask.shape) {
            case srxr::config::MaskShape::Box:
                p.shape = MaskShape::Box;
                p.pose = toXrPose(mask.box.pose);
                p.size = {mask.box.halfExtents.x, mask.box.halfExtents.y, mask.box.halfExtents.z};
                break;
            case srxr::config::MaskShape::Cylinder:
                p.shape = MaskShape::Cylinder;
                p.pose = toXrPose(mask.cylinder.pose);
                p.size = {mask.cylinder.radius, mask.cylinder.halfHeight, 0.0f};
                break;
            case srxr::config::MaskShape::Torus:
                p.shape = MaskShape::Torus;
                p.pose = toXrPose(mask.torus.pose);
                p.size = {mask.torus.majorRadius, mask.torus.minorRadius, 0.0f};
                break;
        }
        p.rotatesWithSteering = mask.turnsWithWheel && masks.hub.has_value();
        out.primitives.push_back(p);
    }
    if (masks.hub) {
        out.hubAxis = {masks.hub->axis.x, masks.hub->axis.y, masks.hub->axis.z};
        out.hubCenter = {masks.hub->center.x, masks.hub->center.y, masks.hub->center.z};
    }
    return out;
}
