#pragma once

#include "RigConfig.hpp"
#include "RigConfig.h"  // src/config
#include "RigMath.h"

// Between the shared code's types (src/config, src/detection) and the bench's (M8).

// rig.json's active masks, already grown by their margins, as the shapes the bench draws.
RigConfig rigDrawing(const srxr::config::ActiveMasks& masks);

srxr::detection::Pose toRigPose(const XrPosef& pose);
XrPosef toXrPose(const srxr::detection::Pose& pose);
