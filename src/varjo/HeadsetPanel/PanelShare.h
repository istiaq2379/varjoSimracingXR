#pragma once

// PanelShare: IF-12, the shared memory between the launcher, which draws the headset menu,
// and the layer inside the game, which only shows it (M5; SR-19, SR-11, UT-38). Both sides
// build this file, so the layout, the limits and the rules are in one place.
//
// Plain C++17 with no Windows, OpenXR or D3D headers. Windows is behind PanelShareOs
// (PanelShareWin.h has the real one), so a test runs writer and reader on a block in its
// own memory. The picture itself is a D3D11 texture (PanelTexture.h).
//
// Who writes what: the launcher writes the whole block, the layer writes nothing and maps
// it read-only.
//
// Consistency, without either side waiting: PanelShareBlock::sequence is a sequence lock.
// The writer makes it odd, writes the fields, makes it even. The reader copies the fields
// and keeps the copy only if the sequence was the same even number before and after; else
// it keeps what it had and looks again at the next frame. A launcher that dies half way
// leaves it odd; the next launcher starts from there.
//
// Everything read is untrusted, because it feeds code inside the game: the reader takes a
// block only when its magic, version, size, flags, format and every number are in the
// limits below. No string, pointer or offset is ever read from the block.
//
// The launcher's order of work:
//   1. PanelShareWriter::start.
//   2. Create the texture (createPanelTexture) with a new textureId, draw into it.
//   3. publish with that textureId, a new pictureNumber and open as the menu is.
//   4. For each change: take the texture's keyed mutex, draw, release it, then publish the
//      next pictureNumber. To open the menu, publish the first picture and open together,
//      so an old selection is never shown.
//   5. Another picture size: a new texture with a new textureId, never the same id again.
//   6. stop, then release the texture.

#include "PanelError.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace srxr::panel
{
// ---- Limits of the format. launcher.schema.json's headsetMenu has the same ranges. ----

inline constexpr uint32_t kPanelMagic = 0x50585253u;  // "SRXP" in memory
inline constexpr uint32_t kPanelVersion = 1;
inline constexpr uint32_t kPanelMinPixels = 256;
inline constexpr uint32_t kPanelMaxPixels = 2048;
inline constexpr float kPanelMinDistanceM = 0.3f;
inline constexpr float kPanelMaxDistanceM = 5.0f;
inline constexpr float kPanelMinBelowEyeM = -1.0f;
inline constexpr float kPanelMaxBelowEyeM = 1.0f;
inline constexpr float kPanelMinWidthM = 0.1f;
inline constexpr float kPanelMaxWidthM = 3.0f;

// Picture formats, as DXGI_FORMAT values. Whichever is used, the bytes are sRGB-encoded
// colour, as a desktop window has them (Dear ImGui's output is).
inline constexpr uint32_t kFormatRgba8 = 28;      // DXGI_FORMAT_R8G8B8A8_UNORM, what createPanelTexture makes
inline constexpr uint32_t kFormatRgba8Srgb = 29;  // DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
inline constexpr uint32_t kFormatBgra8 = 87;      // DXGI_FORMAT_B8G8R8A8_UNORM
inline constexpr uint32_t kFormatBgra8Srgb = 91;  // DXGI_FORMAT_B8G8R8A8_UNORM_SRGB

// ---- The block ---------------------------------------------------------------------

// The mapping is always this large, in every version, so a reader can map it before it
// knows the version. New sections are all zeros.
inline constexpr size_t kPanelMappingBytes = 4096;

// Atomics so that a torn read is a wrong number and never undefined behaviour. floats are
// stored as their bits. The first 32 bytes keep their meaning in every version, so a
// launcher can tell whether another one, older or newer, still owns the block.
struct PanelShareBlock {
    std::atomic<uint32_t> magic;     // 0: no launcher has it now
    std::atomic<uint32_t> version;
    std::atomic<uint32_t> size;      // sizeof(PanelShareBlock) of that version
    std::atomic<uint32_t> sequence;  // odd: being written
    std::atomic<uint32_t> launcherPid;
    std::atomic<uint32_t> launcherStartLow;  // the process's start time (Windows FILETIME)
    std::atomic<uint32_t> launcherStartHigh;
    std::atomic<uint32_t> reserved;  // 0
    // Version 1 from here.
    std::atomic<uint32_t> flags;  // kPanelFlagOpen; other bits must be 0
    std::atomic<uint32_t> openCount;
    std::atomic<uint32_t> textureId;
    std::atomic<uint32_t> pictureNumber;
    std::atomic<uint32_t> widthPixels;
    std::atomic<uint32_t> heightPixels;
    std::atomic<uint32_t> format;
    std::atomic<uint32_t> distanceBits;
    std::atomic<uint32_t> belowEyeBits;
    std::atomic<uint32_t> widthBits;
    std::atomic<uint32_t> adapterLow;  // the LUID of the launcher's graphics adapter
    std::atomic<uint32_t> adapterHigh;
};
inline constexpr uint32_t kPanelFlagOpen = 1u;

static_assert(std::atomic<uint32_t>::is_always_lock_free && sizeof(std::atomic<uint32_t>) == 4, "the block is shared between processes");
static_assert(sizeof(PanelShareBlock) == 80 && alignof(PanelShareBlock) == 4, "IF-12: a changed layout needs a new kPanelVersion");
static_assert(sizeof(PanelShareBlock) <= kPanelMappingBytes);

// A process, so that a reused process id isn't taken for the launcher.
struct PanelProcess {
    uint32_t pid = 0;
    uint64_t startTime = 0;
};
inline bool operator==(const PanelProcess& a, const PanelProcess& b) { return a.pid == b.pid && a.startTime == b.startTime; }
inline bool operator!=(const PanelProcess& a, const PanelProcess& b) { return !(a == b); }

// What the launcher says. publish fills in nothing: every field is the caller's.
struct PanelContent {
    bool open = false;
    uint32_t textureId = 0;      // names the texture (panelTextureName); 0: none yet
    uint32_t pictureNumber = 0;  // another number for each new picture; 0: none drawn yet
    uint32_t widthPixels = 0;    // the texture's size and format
    uint32_t heightPixels = 0;
    uint32_t format = kFormatRgba8;
    float distanceM = 0.0f;  // level, from the eyes to the panel
    float belowEyeM = 0.0f;  // the panel's centre below eye height; negative: above
    float widthM = 0.0f;     // the height follows from the picture's shape
    uint64_t adapterLuid = 0;  // low part in the low 32 bits; 0: not known
};

// What the layer reads.
struct PanelState {
    PanelContent content;
    uint32_t openCount = 0;  // goes up at each opening, also from one launcher to the next, so an opening between two frames still counts
    PanelProcess launcher;
};

// Whether every number is allowed: finite, in the limits above, a known format, and a
// texture and a picture when open. The writer refuses to publish and the reader refuses
// to use what fails this. error names the field.
bool checkPanelContent(const PanelContent& content, PanelError& error) noexcept;

// ---- Windows, or a test's stand-in ---------------------------------------------------

// One object serves one writer or one reader, from one thread at a time. It holds at most
// one block and watches at most one process.
class PanelShareOs
{
public:
    virtual ~PanelShareOs() = default;

    // Writer: creates the block, or opens the one that is there (a layer may still hold
    // the last launcher's). nullptr with the cause on failure.
    virtual PanelShareBlock* createBlock(PanelError& error) noexcept = 0;
    // Reader: the launcher's block, read-only. nullptr when there is none (error stays
    // empty) or it can't be opened (error says why). Must not wait or allocate on the heap.
    virtual const PanelShareBlock* openBlock(PanelError& error) noexcept = 0;
    // Lets go of the block from either call. Safe without one.
    virtual void closeBlock() noexcept = 0;

    virtual PanelProcess currentProcess() noexcept = 0;
    // Starts watching a process instead of the one before. False when it isn't running, or
    // that id now belongs to a process with another start time.
    virtual bool watchProcess(const PanelProcess& process, PanelError& error) noexcept = 0;
    // Whether the watched process still runs; false without one. Must not wait.
    virtual bool watchedProcessRunning() noexcept = 0;
    virtual void stopWatching() noexcept = 0;
};

// ---- The launcher's side ----------------------------------------------------------------

// Not thread-safe. No member throws.
class PanelShareWriter
{
public:
    explicit PanelShareWriter(PanelShareOs& os) noexcept : m_os(os) {}
    ~PanelShareWriter() { stop(); }
    PanelShareWriter(const PanelShareWriter&) = delete;
    PanelShareWriter& operator=(const PanelShareWriter&) = delete;

    // Creates or takes over the block. The block then still says "no launcher" until the
    // first publish. False with the cause: no shared memory, or another launcher that is
    // still running has it.
    bool start(PanelError& error) noexcept;
    bool started() const noexcept { return m_block != nullptr; }

    // Writes one consistent state. False with the cause, and the block unchanged, when not
    // started, when checkPanelContent refuses it, or when another launcher took the block.
    bool publish(const PanelContent& content, PanelError& error) noexcept;

    // Says "no launcher" and lets go of the block. The destructor does it too.
    void stop() noexcept;

private:
    bool ownedByAnother() noexcept;
    uint32_t beginWrite() noexcept;
    void endWrite(uint32_t oddSequence) noexcept;

    PanelShareOs& m_os;
    PanelShareBlock* m_block = nullptr;
    PanelProcess m_self;
    bool m_open = false;
    uint32_t m_openCount = 0;
};

// ---- The layer's side -------------------------------------------------------------------

enum class PanelShareStatus : uint32_t {
    NoLauncher,  // no block, or one no launcher has published to
    Refused,     // the block or its launcher can't be used; error() says why
    Stopped,     // the launcher went away with the menu open
    Ready,       // state() is good
};

// Not thread-safe. No member throws, waits, or allocates on the heap.
class PanelShareReader
{
public:
    // lookupIntervalNs: the least time between two looks for a block while there is none.
    PanelShareReader(PanelShareOs& os, int64_t lookupIntervalNs) noexcept : m_os(os), m_lookupIntervalNs(lookupIntervalNs) {}
    ~PanelShareReader() { close(); }
    PanelShareReader(const PanelShareReader&) = delete;
    PanelShareReader& operator=(const PanelShareReader&) = delete;

    // Once per frame. While nothing changes and the menu is closed this reads one number.
    // While it is open it also asks whether the launcher still runs. A new launcher that
    // takes over the block is picked up here (state().launcher changes). After Stopped, or
    // when the launcher's process can't be watched, the block is let go of and looked for
    // again at the lookup interval.
    PanelShareStatus read(int64_t nowNs) noexcept;

    const PanelState& state() const noexcept { return m_state; }  // only after Ready
    const char* error() const noexcept { return m_error.text; }   // after Refused and Stopped

    void close() noexcept;  // lets go of everything; read starts again

private:
    PanelShareStatus take(const PanelShareBlock& copy, int64_t nowNs) noexcept;
    PanelShareStatus letGo(PanelShareStatus status, int64_t nowNs) noexcept;

    PanelShareOs& m_os;
    const int64_t m_lookupIntervalNs;
    const PanelShareBlock* m_block = nullptr;
    bool m_lookedBefore = false;
    int64_t m_lastLookupNs = 0;
    bool m_haveSequence = false;
    uint32_t m_sequence = 0;  // of the last state taken
    PanelShareStatus m_status = PanelShareStatus::NoLauncher;
    PanelState m_state;
    PanelProcess m_watched;
    PanelError m_error;
};
}  // namespace srxr::panel
