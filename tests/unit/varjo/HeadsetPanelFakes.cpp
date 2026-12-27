// The fakes of HeadsetPanelTestSupport.hpp: the launcher's side of Windows, and the picture.
#include "HeadsetPanelTestSupport.hpp"

#include <algorithm>

namespace panel_test
{
using namespace srxr::panel;

PanelContent goodContent()
{
    PanelContent c;
    c.open = false;
    c.textureId = 1;
    c.pictureNumber = 1;
    c.widthPixels = 1024;
    c.heightPixels = 768;
    c.format = kFormatRgba8;
    c.distanceM = 1.0f;
    c.belowEyeM = 0.2f;
    c.widthM = 0.8f;
    c.adapterLuid = 0x0000000300000007ull;
    return c;
}

void ShareWorld::kill(const PanelProcess& process)
{
    running.erase(std::remove(running.begin(), running.end(), process), running.end());
}

std::vector<uint32_t> snapshot(const PanelShareBlock& b)
{
    return {b.magic, b.version, b.size, b.sequence, b.launcherPid, b.launcherStartLow, b.launcherStartHigh, b.reserved, b.flags, b.openCount,
        b.textureId, b.pictureNumber, b.widthPixels, b.heightPixels, b.format, b.distanceBits, b.belowEyeBits, b.widthBits, b.adapterLow,
        b.adapterHigh};
}

FakeShareOs::FakeShareOs(ShareWorld& w, PanelProcess process) : world(w), self(process)
{
    if (!runs(process)) world.running.push_back(process);
}

bool FakeShareOs::runs(const PanelProcess& process) const noexcept
{
    return std::find(world.running.begin(), world.running.end(), process) != world.running.end();
}

PanelShareBlock* FakeShareOs::createBlock(PanelError& error) noexcept
{
    if (world.createFails) {
        error.set("the fake has no shared memory");
        return nullptr;
    }
    world.exists = true;
    mapped = true;
    return &world.block;
}

const PanelShareBlock* FakeShareOs::openBlock(PanelError& error) noexcept
{
    ++lookups;
    if (world.openFails) {
        error.set("the fake refuses access");
        return nullptr;
    }
    if (!world.exists) return nullptr;
    mapped = true;
    return &world.block;
}

bool FakeShareOs::watchProcess(const PanelProcess& process, PanelError& error) noexcept
{
    watching = runs(process);
    if (!watching) {
        error.set("the fake process %u isn't running", process.pid);
        return false;
    }
    watched = process;
    return true;
}

bool FakeShareOs::watchedProcessRunning() noexcept
{
    ++runningChecks;
    return watching && runs(watched);
}

bool FakePicture::startSession(const PanelPictureSession& session, PanelError& error) noexcept
{
    s.session = session;
    if (!s.startSucceeds) error.set("the fake picture can't start");
    return s.startSucceeds;
}

PictureStep FakePicture::prepare(const PanelPictureSource& source, PanelError& error) noexcept
{
    ++s.prepares;
    s.source = source;
    s.prepared = s.prepareGives == PictureStep::Done;
    if (s.prepareGives == PictureStep::TextureFailed) error.set("the fake texture is gone");
    if (s.prepareGives == PictureStep::SessionFailed) error.set("the fake swapchain failed");
    return s.prepareGives;
}

PictureStep FakePicture::copy(PanelError& error) noexcept
{
    ++s.copies;
    if (!s.prepared) ++s.copiesWithoutPrepare;
    if (s.copyGives == PictureStep::TextureFailed) error.set("the fake texture was abandoned");
    if (s.copyGives == PictureStep::SessionFailed) error.set("the fake device was removed");
    return s.copyGives;
}

void FakePicture::endSession(bool sessionExists) noexcept
{
    ++(sessionExists ? s.endsWithSession : s.endsWithoutSession);
    s.prepared = false;
}
}  // namespace panel_test
