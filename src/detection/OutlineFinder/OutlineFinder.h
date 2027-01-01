#pragma once

// OutlineFinder: a steering wheel's or button box's outline from a picture of it, and where
// that part is in the headset's camera pictures (M7b; SR-20, IF-13, UT-40). Used once,
// during setup; the result is saved as a static mask. Nothing here runs while racing.
//
// Plain C++17 with no image library and no trained model: the outline is matched to the edges
// in the camera pictures. Its limits follow from that: the part's front must be about flat,
// its real width must be known, and it must stand out from what is behind it. It says that it
// isn't sure rather than guess (nullopt with the cause, one sentence for the person).
//
// Pictures stay in memory: nothing here reads or writes a file.

#include "MaskGeometry.h"
#include "RigMath.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace srxr::detection
{
// --- The outline, from the loaded picture --------------------------------------------------

// Rows from the top, 4 bytes a pixel: red, green, blue, alpha.
struct ColourPicture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

struct OutlineLimits {
    int backgroundTolerance = 0;  // how far a colour may be from the background's, 0 to 255
    double minAreaShare = 0.0;    // the part's least share of the picture
    std::size_t points = 0;       // points along the outline, at least 16
};

// A place in a picture, in pixels from its top left corner.
struct PixelRect {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
};

// The part's outer edge as seen from straight ahead, in metres, x right and y up, around the
// middle of its bounding rectangle. Evenly spaced points.
struct PartOutline {
    struct Point {
        float x = 0.0f, y = 0.0f;
        float normalX = 0.0f, normalY = 0.0f;  // unit, outwards
    };
    std::vector<Point> points;
    float widthM = 0.0f;
    float heightM = 0.0f;
    PixelRect inPicture;  // its bounding rectangle, in the picture it came from
};

// The picture shows the whole part from straight ahead, either cut out (transparent around it)
// or on a plain background. widthM: the part's real width.
std::optional<PartOutline> outlineFromPicture(const ColourPicture& picture, double widthM, const OutlineLimits& limits, std::string& error);

// --- The part, in the camera pictures --------------------------------------------------------

// One eye's picture (IF-13) with the lens distortion already taken out: a point at (x, y, z)
// of the camera (x right, y up, looking along -z) is at column cx + fx * x / -z and row
// cy - fy * y / -z, where (0, 0) is the middle of the first pixel.
struct CameraPicture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> grey;
    float fx = 0.0f, fy = 0.0f, cx = 0.0f, cy = 0.0f;
    Pose cameraInRig;
};

// Where to look: around the place the mask has now.
struct PartSearch {
    Pose start;             // the outline's pose: its x right, y up, z towards the driver
    float positionM = 0.0f;  // to each side, on each axis
    float angleRad = 0.0f;   // about each axis
    float positionStepM = 0.0f;
    float angleStepRad = 0.0f;
};

struct FindLimits {
    float edgeContrast = 0.0f;    // grey levels from one pixel to the next that make an edge
    float searchPx = 0.0f;        // how far from an edge the outline is still pulled to it
    float matchPx = 0.0f;         // an outline point this near an edge lies on it
    float minMatchedShare = 0.0f; // of the outline points, over all pictures
    float maxErrorM = 0.0f;       // two answers further apart than this: not sure
};

struct FoundPart {
    Pose partInRig;
    float matchedShare = 0.0f;
    float meanErrorPx = 0.0f;  // of the matched points
};

// Takes one picture per eye (one alone works less well). Takes a second or so.
std::optional<FoundPart> findPart(const PartOutline& outline, const std::vector<CameraPicture>& pictures, const PartSearch& search,
    const FindLimits& limits, std::string& error);

// --- The mask --------------------------------------------------------------------------------

// The box whose front is the found outline's rectangle, depthM deep away from the driver; or
// the ring around it, its tube tubeRadiusM thick, outer edge on the outline. nullopt when the
// outline is further than maxErrorM from that shape's edge anywhere: then that shape doesn't
// fit this part.
std::optional<Box> boxMask(const PartOutline& outline, const FoundPart& found, float depthM, float maxErrorM, std::string& error);
std::optional<Torus> ringMask(const PartOutline& outline, const FoundPart& found, float tubeRadiusM, float maxErrorM, std::string& error);
}  // namespace srxr::detection
