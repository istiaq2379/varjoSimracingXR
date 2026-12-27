#include "PanelShare.h"

#include <cmath>
#include <cstring>

namespace srxr::panel
{
namespace
{
constexpr auto kRelaxed = std::memory_order_relaxed;

// A writer needs well under a microsecond, so a second try nearly always succeeds; after
// that the next frame looks again.
constexpr int kReadTries = 2;

uint32_t bitsOf(float value) noexcept
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

float floatOf(uint32_t bits) noexcept
{
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// NaN fails both comparisons, so it is never in range.
bool inRange(float value, float low, float high, const char* name, PanelError& error) noexcept
{
    if (value >= low && value <= high) {
        return true;
    }
    error.set("%s %g is outside %g to %g", name, static_cast<double>(value), static_cast<double>(low), static_cast<double>(high));
    return false;
}

PanelProcess ownerOf(const PanelShareBlock& block) noexcept
{
    return {block.launcherPid.load(kRelaxed),
        (static_cast<uint64_t>(block.launcherStartHigh.load(kRelaxed)) << 32) | block.launcherStartLow.load(kRelaxed)};
}

// Copies the block when it is not being written: false when it was.
bool copyBlock(const PanelShareBlock& from, PanelShareBlock& to, uint32_t& sequence) noexcept
{
    for (int i = 0; i < kReadTries; ++i) {
        const uint32_t before = from.sequence.load(std::memory_order_acquire);
        if ((before & 1u) != 0) {
            continue;
        }
        const auto copy = [](const std::atomic<uint32_t>& a, std::atomic<uint32_t>& b) { b.store(a.load(kRelaxed), kRelaxed); };
        copy(from.magic, to.magic);
        copy(from.version, to.version);
        copy(from.size, to.size);
        copy(from.launcherPid, to.launcherPid);
        copy(from.launcherStartLow, to.launcherStartLow);
        copy(from.launcherStartHigh, to.launcherStartHigh);
        copy(from.flags, to.flags);
        copy(from.openCount, to.openCount);
        copy(from.textureId, to.textureId);
        copy(from.pictureNumber, to.pictureNumber);
        copy(from.widthPixels, to.widthPixels);
        copy(from.heightPixels, to.heightPixels);
        copy(from.format, to.format);
        copy(from.distanceBits, to.distanceBits);
        copy(from.belowEyeBits, to.belowEyeBits);
        copy(from.widthBits, to.widthBits);
        copy(from.adapterLow, to.adapterLow);
        copy(from.adapterHigh, to.adapterHigh);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (from.sequence.load(kRelaxed) == before) {
            sequence = before;
            return true;
        }
    }
    return false;
}
}  // namespace

bool checkPanelContent(const PanelContent& content, PanelError& error) noexcept
{
    if (content.widthPixels < kPanelMinPixels || content.widthPixels > kPanelMaxPixels || content.heightPixels < kPanelMinPixels ||
        content.heightPixels > kPanelMaxPixels) {
        error.set("picture size %ux%u is outside %u to %u", content.widthPixels, content.heightPixels, kPanelMinPixels, kPanelMaxPixels);
        return false;
    }
    if (content.format != kFormatRgba8 && content.format != kFormatRgba8Srgb && content.format != kFormatBgra8 && content.format != kFormatBgra8Srgb) {
        error.set("picture format %u is not a known one", content.format);
        return false;
    }
    if (!inRange(content.distanceM, kPanelMinDistanceM, kPanelMaxDistanceM, "distance", error) ||
        !inRange(content.belowEyeM, kPanelMinBelowEyeM, kPanelMaxBelowEyeM, "height below the eyes", error) ||
        !inRange(content.widthM, kPanelMinWidthM, kPanelMaxWidthM, "width", error)) {
        return false;
    }
    if (content.open && (content.textureId == 0 || content.pictureNumber == 0)) {
        error.set("open without a picture (texture %u, picture %u)", content.textureId, content.pictureNumber);
        return false;
    }
    return true;
}

// ---- Writer ----------------------------------------------------------------------------

uint32_t PanelShareWriter::beginWrite() noexcept
{
    // "| 1": a launcher that died while writing left it odd already.
    const uint32_t odd = m_block->sequence.load(kRelaxed) | 1u;
    m_block->sequence.store(odd, kRelaxed);
    // A reader that sees any field written after this fence also sees the odd number.
    std::atomic_thread_fence(std::memory_order_release);
    return odd;
}

void PanelShareWriter::endWrite(uint32_t oddSequence) noexcept { m_block->sequence.store(oddSequence + 1u, std::memory_order_release); }

bool PanelShareWriter::ownedByAnother() noexcept
{
    if (m_block->magic.load(kRelaxed) != kPanelMagic) {
        return false;
    }
    const PanelProcess owner = ownerOf(*m_block);
    if (owner == m_self) {
        return false;
    }
    PanelError ignored;
    const bool running = m_os.watchProcess(owner, ignored);
    m_os.stopWatching();
    return running;
}

bool PanelShareWriter::start(PanelError& error) noexcept
{
    stop();
    m_self = m_os.currentProcess();
    m_block = m_os.createBlock(error);
    if (m_block == nullptr) {
        return false;
    }
    if (ownedByAnother()) {
        error.set("another launcher (process %u) shows the headset menu", ownerOf(*m_block).pid);
        m_block = nullptr;
        m_os.closeBlock();
        return false;
    }
    // Until the first publish nobody owns it; a dead launcher's menu must not stay open.
    const uint32_t odd = beginWrite();
    m_block->magic.store(0, kRelaxed);
    m_block->flags.store(0, kRelaxed);
    endWrite(odd);
    m_open = false;
    // Goes on from the launcher before: the layer may have seen that one's menu open and no
    // frame since, and must see this one's opening as a new one. New memory holds 0.
    m_openCount = m_block->openCount.load(kRelaxed);
    return true;
}

bool PanelShareWriter::publish(const PanelContent& content, PanelError& error) noexcept
{
    if (m_block == nullptr) {
        error.set("the headset menu's shared memory isn't open");
        return false;
    }
    if (!checkPanelContent(content, error)) {
        return false;
    }
    if (ownedByAnother()) {
        error.set("another launcher (process %u) took over the headset menu", ownerOf(*m_block).pid);
        return false;
    }
    if (content.open && !m_open) {
        ++m_openCount;
    }
    m_open = content.open;

    const uint32_t odd = beginWrite();
    m_block->magic.store(kPanelMagic, kRelaxed);
    m_block->version.store(kPanelVersion, kRelaxed);
    m_block->size.store(static_cast<uint32_t>(sizeof(PanelShareBlock)), kRelaxed);
    m_block->launcherPid.store(m_self.pid, kRelaxed);
    m_block->launcherStartLow.store(static_cast<uint32_t>(m_self.startTime), kRelaxed);
    m_block->launcherStartHigh.store(static_cast<uint32_t>(m_self.startTime >> 32), kRelaxed);
    m_block->reserved.store(0, kRelaxed);
    m_block->flags.store(content.open ? kPanelFlagOpen : 0u, kRelaxed);
    m_block->openCount.store(m_openCount, kRelaxed);
    m_block->textureId.store(content.textureId, kRelaxed);
    m_block->pictureNumber.store(content.pictureNumber, kRelaxed);
    m_block->widthPixels.store(content.widthPixels, kRelaxed);
    m_block->heightPixels.store(content.heightPixels, kRelaxed);
    m_block->format.store(content.format, kRelaxed);
    m_block->distanceBits.store(bitsOf(content.distanceM), kRelaxed);
    m_block->belowEyeBits.store(bitsOf(content.belowEyeM), kRelaxed);
    m_block->widthBits.store(bitsOf(content.widthM), kRelaxed);
    m_block->adapterLow.store(static_cast<uint32_t>(content.adapterLuid), kRelaxed);
    m_block->adapterHigh.store(static_cast<uint32_t>(content.adapterLuid >> 32), kRelaxed);
    endWrite(odd);
    return true;
}

void PanelShareWriter::stop() noexcept
{
    if (m_block == nullptr) {
        return;
    }
    if (!ownedByAnother()) {
        const uint32_t odd = beginWrite();
        m_block->magic.store(0, kRelaxed);
        m_block->flags.store(0, kRelaxed);
        endWrite(odd);
    }
    m_block = nullptr;
    m_os.closeBlock();
}

// ---- Reader ----------------------------------------------------------------------------

void PanelShareReader::close() noexcept
{
    if (m_block != nullptr) {
        m_block = nullptr;
        m_os.closeBlock();
    }
    m_os.stopWatching();
    m_watched = PanelProcess{};
    m_haveSequence = false;
    m_lookedBefore = false;
    m_status = PanelShareStatus::NoLauncher;
    m_error.text[0] = '\0';
}

// The status stays until a later lookup finds something else, so a cause isn't lost.
PanelShareStatus PanelShareReader::letGo(PanelShareStatus status, int64_t nowNs) noexcept
{
    const PanelError why = m_error;
    close();
    m_error = why;
    m_status = status;
    m_lookedBefore = true;
    m_lastLookupNs = nowNs;
    return status;
}

PanelShareStatus PanelShareReader::read(int64_t nowNs) noexcept
{
    if (m_block == nullptr) {
        // A clock that went back looks again rather than never.
        if (m_lookedBefore && nowNs >= m_lastLookupNs && nowNs - m_lastLookupNs < m_lookupIntervalNs) {
            return m_status;
        }
        m_lookedBefore = true;
        m_lastLookupNs = nowNs;
        PanelError error;
        m_block = m_os.openBlock(error);
        if (m_block == nullptr) {
            m_error = error;
            m_status = error.text[0] != '\0' ? PanelShareStatus::Refused : PanelShareStatus::NoLauncher;
            return m_status;
        }
        m_haveSequence = false;
        m_status = PanelShareStatus::NoLauncher;
    }

    if (!m_haveSequence || m_block->sequence.load(std::memory_order_acquire) != m_sequence) {
        PanelShareBlock copy{};
        uint32_t sequence = 0;
        if (copyBlock(*m_block, copy, sequence)) {
            m_haveSequence = true;
            m_sequence = sequence;
            m_status = take(copy, nowNs);
            if (m_block == nullptr) {
                return m_status;  // take let go of it
            }
        }
        // Else it is being written: the last state stands for this frame.
    }

    if (m_status == PanelShareStatus::Ready && m_state.content.open && !m_os.watchedProcessRunning()) {
        m_error.set("the launcher (process %u) stopped with the menu open", m_watched.pid);
        return letGo(PanelShareStatus::Stopped, nowNs);
    }
    return m_status;
}

PanelShareStatus PanelShareReader::take(const PanelShareBlock& copy, int64_t nowNs) noexcept
{
    const uint32_t magic = copy.magic.load(kRelaxed);
    if (magic == 0) {
        return PanelShareStatus::NoLauncher;
    }
    const uint32_t version = copy.version.load(kRelaxed);
    const uint32_t size = copy.size.load(kRelaxed);
    if (magic != kPanelMagic) {
        m_error.set("the headset menu's shared memory isn't SimRacingXR's (magic 0x%08X)", magic);
        return PanelShareStatus::Refused;
    }
    if (version != kPanelVersion || size != sizeof(PanelShareBlock)) {
        m_error.set("the launcher's headset menu has version %u (%u bytes), this layer knows version %u (%u bytes)", version, size, kPanelVersion,
            static_cast<unsigned>(sizeof(PanelShareBlock)));
        return PanelShareStatus::Refused;
    }
    const uint32_t flags = copy.flags.load(kRelaxed);
    if ((flags & ~kPanelFlagOpen) != 0) {
        m_error.set("the headset menu's shared memory has unknown flags 0x%08X", flags);
        return PanelShareStatus::Refused;
    }

    PanelState state;
    state.content.open = (flags & kPanelFlagOpen) != 0;
    state.content.textureId = copy.textureId.load(kRelaxed);
    state.content.pictureNumber = copy.pictureNumber.load(kRelaxed);
    state.content.widthPixels = copy.widthPixels.load(kRelaxed);
    state.content.heightPixels = copy.heightPixels.load(kRelaxed);
    state.content.format = copy.format.load(kRelaxed);
    state.content.distanceM = floatOf(copy.distanceBits.load(kRelaxed));
    state.content.belowEyeM = floatOf(copy.belowEyeBits.load(kRelaxed));
    state.content.widthM = floatOf(copy.widthBits.load(kRelaxed));
    state.content.adapterLuid = (static_cast<uint64_t>(copy.adapterHigh.load(kRelaxed)) << 32) | copy.adapterLow.load(kRelaxed);
    state.openCount = copy.openCount.load(kRelaxed);
    state.launcher = ownerOf(copy);
    PanelError why;
    if (!checkPanelContent(state.content, why)) {
        m_error.set("the headset menu's shared memory is refused: %.120s", why.text);
        return PanelShareStatus::Refused;
    }

    if (state.launcher != m_watched) {
        if (!m_os.watchProcess(state.launcher, why)) {
            m_error.set("the launcher (process %u) can't be watched: %.120s", state.launcher.pid, why.text);
            return letGo(PanelShareStatus::Refused, nowNs);
        }
        m_watched = state.launcher;
    }
    m_state = state;
    return PanelShareStatus::Ready;
}
}  // namespace srxr::panel
