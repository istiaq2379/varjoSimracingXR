#pragma once

#include <openxr/openxr.h>

#include <vector>

// What the bench draws of the rig: rig.json's masks as RigDrawing.cpp turns them into shapes.
// All dimensions in metres, in rig space.

enum class MaskShape {
    Box,
    Cylinder,  // axis along local Y
    Torus,     // ring around local Y
};

struct MaskPrimitive {
    MaskShape shape = MaskShape::Box;
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    // Box: half extents. Cylinder: x = radius, y = half height. Torus: x = ring radius, y = tube radius.
    XrVector3f size{0.1f, 0.1f, 0.1f};
    bool rotatesWithSteering = false;
};

struct RigConfig {
    std::vector<MaskPrimitive> primitives;

    // What the wheel turns about: a point, and the axis away from the driver.
    XrVector3f hubAxis{0.0f, 0.0f, -1.0f};
    XrVector3f hubCenter{0.0f, 0.0f, 0.0f};
};

// Per-frame state handed to the renderer.
struct RigState {
    XrPosef rigPose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    float steeringAngleRadians = 0.0f;  // positive: to the right
    bool visible = true;
    // False draws solid shaded geometry for calibration; true draws an alpha-0 passthrough cutout.
    bool maskMode = false;
    // Opaque background. Without it the whole view is already passthrough and the cutout is invisible.
    bool virtualEnvironment = true;
    XrVector3f environmentColor{0.05f, 0.06f, 0.09f};
    // Index into RigConfig::primitives currently being edited, or -1.
    int selectedPrimitive = -1;
};
