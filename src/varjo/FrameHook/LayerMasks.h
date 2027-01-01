#pragma once

// LayerMasks: the masks the layer cuts in one session, and the one combined mesh it
// draws them with (M4 "Masks from a rig profile"; SR-01, SR-07, SR-14; IF-02 "mask
// volumes in"; UT-14, UT-15). Plain C++17 with no OpenXR or platform headers, so it is
// unit-tested anywhere.
//
// A mask is a MaskGeometry primitive (box, cylinder or torus, pose included) plus how
// it is drawn: a margin, a soft edge and how much of the real world shows through it.
// FrameHook turns the session's list into one mesh with one alpha per vertex at session
// start (buildMaskMesh), hands both to the MaskRenderer once, and never touches them on
// the frame path.
//
// Alpha. The renderer writes alpha with blend op MIN (MaskRenderer.h), so the smallest
// alpha drawn at a pixel wins: overlapping shells and overlapping masks combine without
// any draw order, and a mask can only ever lower the game's alpha.
//   core shell:  the primitive inflated by marginM, alpha a0 = 1 - realWorld
//   soft ring i (i = 1 .. softSteps): the primitive inflated by marginM + softM * i / softSteps,
//                alpha a0 + (1 - a0) * i / (softSteps + 1)
// So alpha steps from a0 at the mask's surface towards 1 over softM metres outward,
// and the game's own alpha (1 after the force-alpha-one pass) stands beyond the last
// ring. Rings are shells of the same primitive grown by MaskGeometry::inflate (sizes
// and radii, never faces pushed out: plan, Module design, MaskGeometry).
//
// Outline view (MaskSwitches::outline, M6). To check the masks against the real parts, each
// mask gets a line shell: the same primitive grown by the outline's width, drawn as an
// opaque colour before the cores cut their insides out. Meanwhile every mask is its core
// only, without rings, and alpha 0 whatever its real_world, so the line never tints the
// inside. A mask whose line doesn't fit the mesh or can't be inflated is drawn without one.
//
// Refusals. A mask whose values are bad, or whose core or any ring MaskGeometry refuses
// to inflate, is refused on its own with a line saying why; the other masks are still
// drawn. A mask that would take the mesh past the vertex or index cap is refused the
// same way (masks are taken in list order). FrameHook passes every frame through when
// no mask is left.

#include "HandMask.h"
#include "MaskGeometry.h"
#include "MaskRenderer.h"
#include "MaskSwitches.h"
#include "RigKinematics.h"
#include "RigConfig.h"

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace srxr
{
struct MaskSettings;

// The primitive, with its pose, in the mask anchor's space (MaskSettings box_anchor;
// for rig.json's masks that is rig space, the game's reference space until Anchoring).
using MaskPrimitive = std::variant<detection::Box, detection::Cylinder, detection::Torus>;

// Which of the launcher's mask switches (MaskSwitches.h) a mask follows. rig.json's own
// masks are the cabin, the active wheel's the wheel, the active button box's the button
// box. The M3 test box (no config folder) belongs to no group: no switch hides it.
enum class MaskGroup : uint8_t { None, Cabin, Wheel, ButtonBox };

const char* toString(MaskGroup group);  // "none", "cabin", "wheel", "button box"

// True when switchBits (packMaskSwitches) leaves a mask of this group on.
constexpr bool maskSwitchedOn(MaskGroup group, uint32_t switchBits) noexcept
{
    switch (group) {
    case MaskGroup::Cabin:
        return (switchBits & kMaskSwitchCabinOff) == 0;
    case MaskGroup::Wheel:
        return (switchBits & kMaskSwitchWheelOff) == 0;
    case MaskGroup::ButtonBox:
        return (switchBits & kMaskSwitchButtonBoxOff) == 0;
    case MaskGroup::None:
        break;
    }
    return true;
}

struct LayerMask {
    std::string name;               // for the log ("test_box", a rig.json mask's id)
    MaskGroup group = MaskGroup::None;  // the switch it follows (rig.json's masks); None: always drawn
    MaskPrimitive primitive;
    float marginM = 0.0f;           // grows (or, < 0, shrinks) the core shell on every side, metres
    float softM = 0.0f;             // width of the soft edge outside the core, metres, >= 0
    uint32_t softSteps = 0;         // rings across the soft edge; >= 1 when softM > 0, ignored when softM is 0
    float realWorld = 1.0f;         // 0..1: how much of the real world shows inside (1: only the real world)
    uint32_t radialSegments = 0;    // cylinder: segments around the axis (>= kMinSegments)
    uint32_t majorSegments = 0;     // torus: segments around the axis (>= kMinSegments)
    uint32_t minorSegments = 0;     // torus: segments around the tube (>= kMinSegments)
    std::optional<detection::WheelHub> turnsAbout;  // it turns with the steering wheel about this hub
    uint64_t buttonKey = 0;  // wheel::buttonKey of the button that lights it; 0: none
};

// The outline view's line, from rig.json (config::OutlineConfig).
struct MaskOutline {
    float widthM = 0.0f;  // outside the mask's surface, metres
    float color[3] = {};  // red, green, blue, 0..1
};

// The most the combined mask mesh may hold. A fixed safety cap, not a tuning value: it
// bounds the GPU buffers and the draw (mask GPU budget 0.5 ms, SR-07) whatever the list
// asks for. 65536 vertices hold, for example, twelve 32 x 16 tori with four soft rings
// each (12 * 5 * 512 = 30720) twice over; the index cap is six per vertex, a torus's ratio.
// It is rig.json's own cap (config::kMaxMaskMeshVertices, which checkRigDocument and the
// launcher hold to), so a rig the launcher accepts always fits the layer's buffers.
inline constexpr std::size_t kMaxMaskVertices = static_cast<std::size_t>(config::kMaxMaskMeshVertices);
static_assert(kMaxMaskVertices == 65536, "the layer's mesh cap and rig.json's must stay one value");
inline constexpr std::size_t kMaxMaskIndices = 6 * kMaxMaskVertices;

struct MaskMeshLimits {
    std::size_t maxVertices = kMaxMaskVertices;
    std::size_t maxIndices = kMaxMaskIndices;
};

struct MaskMeshReport {
    uint32_t drawn = 0;    // masks in the mesh
    uint32_t refused = 0;  // masks left out
    uint32_t shells = 0;   // core shells plus soft rings in the mesh
    uint32_t skipped = 0;  // masks left out because real_world is 0 (nothing to show)
    uint32_t coreIndices = 0;  // indices [0, coreIndices) are core shells; the soft rings' follow
    uint32_t lineIndices = 0;  // the last ones: line shells
    uint32_t turningVertices = 0;  // the last ones: masks that turn with the steering wheel
    detection::WheelHub hub;       // what those turn about
    std::vector<std::string> lines;  // one per mask: drawn (shape, sizes, rings, alpha, counts) or refused (why)
};

// Rebuilds mesh and alphas (one alpha per mesh vertex) from masks, within limits.
// Allocates (setup or the watcher thread, never the frame path). Returns true when at
// least one mask was drawn. A mask with realWorld 0 is skipped with a line (it would
// write alpha 1, which the MIN blend ignores). The vertices are in mask order, core
// then rings then line, those of the turning masks after all others (one hub for all: a rig
// has one active wheel); the indices are every core shell's first, then every ring's, then every
// line's. outline: draw the outline view with this line; nullptr: the masks as they are.
bool buildMaskMesh(const std::vector<LayerMask>& masks, const MaskMeshLimits& limits, detection::Mesh& mesh, std::vector<float>& alphas,
    MaskMeshReport& report, const MaskOutline* outline = nullptr);

// The latest combined mesh, handed from the thread that builds it to the render thread
// (M4: rig.json changes while the game runs). Writers: instance setup, then the rig.json
// watcher thread (RigMaskWatcher.h). Readers: session start (read, may wait) and the
// release hook on the render thread (tryUse, latestGeneration: never wait, never allocate).
//
// Two slots behind a mutex. The writer builds the next mesh in its own storage, off the
// frame path, and only copies it in here; reserve sizes both slots once, so a publish
// within the reserved size never allocates either. The render thread uses a slot in
// place: the renderer uploads it to its spare GPU buffers in steps, one per frame, each
// under the lock. Until the last step is in, a newer mesh goes to the other slot, so it
// can't hold up the upload under way. A step is skipped when the writer holds the lock and
// tried again on the next frame.
struct MaskMeshCounts {
    uint32_t masks = 0;    // masks drawn
    uint32_t refused = 0;  // masks left out
    uint32_t shells = 0;   // core shells and soft rings
    uint32_t coreIndices = 0;  // indices before this are core shells (MaskMeshReport::coreIndices); 0 with no rings: all core
    uint32_t skipped = 0;      // masks with real_world 0
    uint32_t lineIndices = 0;  // the last indices: line shells (MaskMeshReport::lineIndices)
    float lineColor[3] = {};
    uint32_t turningVertices = 0;  // the last vertices turn with the steering wheel,
    detection::WheelHub hub;       // about this hub
    detection::HandMaskSettings hands;  // not in this mesh: the hands are built every frame (HandMask)
    detection::GameLightSettings light;  // the shade over all of them (GameLight)
};

struct MaskMeshView {
    const float* positions = nullptr;  // three per vertex
    const float* alphas = nullptr;     // one per vertex
    const uint32_t* indices = nullptr;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    MaskMeshCounts counts;  // counts.coreIndices: as MaskMeshData::coreIndexCount
};

// The view as the renderer takes it.
MaskMeshData meshDataOf(const MaskMeshView& view);

class MaskMeshStore
{
public:
    // Room for this many vertices and indices (setup only; allocates).
    void reserve(std::size_t vertices, std::size_t indices);

    // Checks the mesh in full (checkMaskMesh: alphas in 0..1, every index below the
    // vertex count, counts.coreIndices) and copies it in as the newest mesh (generation +
    // 1). False, nothing changed and why set (when given), when alphas doesn't have one
    // value per vertex, the counts don't fit 32 bits or the check fails. Writer threads
    // only: the check loops over the whole mesh, so the render thread never has to.
    bool publish(const detection::Mesh& mesh, const std::vector<float>& alphas, const MaskMeshCounts& counts, std::string* why = nullptr);

    // Render thread. When the lock is free and a mesh newer than seenGeneration is in,
    // calls use(view) under the lock, sets seenGeneration and returns true. Otherwise
    // returns false at once. Never waits or allocates (use must not either).
    template <class Use>
    bool tryTakeNewer(uint64_t& seenGeneration, Use&& use)
    {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock() || m_generation == seenGeneration) {
            return false;
        }
        use(viewOf(m_slots[m_newest]));
        seenGeneration = m_generation;
        return true;
    }

    // Render thread, every frame while a mesh is uploading in steps: when the lock is free
    // and a mesh was published, calls use(view, generation) under the lock and returns
    // true; otherwise false at once. uploading is the generation use kept last time (0:
    // none): use gets that mesh again, unchanged, whatever was published since, else the
    // newest. use returns true to keep its mesh for the next call. So an upload that was
    // started always finishes, however often meshes come. The view may only be read inside
    // use. Never waits.
    template <class Use>
    bool tryUse(uint64_t uploading, Use&& use)
    {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock() || m_generation == 0) {
            return false;
        }
        const Slot& other = m_slots[1 - m_newest];
        const Slot& slot = uploading != 0 && uploading == m_kept && uploading == other.generation ? other : m_slots[m_newest];
        m_kept = use(viewOf(slot), slot.generation) ? slot.generation : 0;
        return true;
    }

    // Setup (may wait): calls use(view) under the lock with the newest mesh and returns
    // its generation; 0, and use not called, when nothing was published yet.
    template <class Use>
    uint64_t read(Use&& use)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_generation == 0) {
            return 0;
        }
        use(viewOf(m_slots[m_newest]));
        return m_generation;
    }

    uint64_t generation() const;
    // The same without the lock (render thread: is there anything newer to take?).
    uint64_t latestGeneration() const { return m_latest.load(std::memory_order_acquire); }

private:
    struct Slot {
        detection::Mesh mesh;
        std::vector<float> alphas;
        MaskMeshCounts counts;
        uint64_t generation = 0;
    };
    static MaskMeshView viewOf(const Slot& slot);

    mutable std::mutex m_mutex;
    // The newest mesh, and room for the next one while the newest is being uploaded.
    Slot m_slots[2];
    int m_newest = 0;
    uint64_t m_kept = 0;  // the generation tryUse's caller still uploads; 0: none
    uint64_t m_generation = 0;
    std::atomic<uint64_t> m_latest{0};  // m_generation, readable without the lock
};

// The masks of `masks` whose group's switch is on in switchBits, in the same order
// (allocates: setup or a watcher thread, never the frame path). hidden, when given, gets
// how many were left out.
std::vector<LayerMask> switchedOnMasks(const std::vector<LayerMask>& masks, uint32_t switchBits, uint32_t* hidden = nullptr);

// The shape's name for the log: "box", "cylinder" or "torus".
const char* shapeName(const MaskPrimitive& primitive);

// The M3 test box from the mask settings (box_center_m, box_size_m, box_rotation_deg),
// as the session's only mask: margin 0, no soft edge, realWorld 1, so the layer cuts
// exactly the M3 hole. Used when there is no config folder for rig.json (RigMasks.h).
std::vector<LayerMask> layerMasksFromSettings(const MaskSettings& settings);
}  // namespace srxr
