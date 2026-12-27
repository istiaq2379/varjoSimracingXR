#pragma once

// Shared by the UT-38 tests: stand-ins for Windows (PanelShareOs) and for the picture
// (PanelPicture), good values to start from, and a count of heap allocations.

#include "PanelPicture.h"
#include "PanelShare.h"

#include <cstdint>
#include <vector>

namespace panel_test
{
// Heap allocations (operator new) of the calling thread between the two calls.
void startCountingAllocations();
uint64_t stopCountingAllocations();

// Values the launcher could really publish. Closed.
srxr::panel::PanelContent goodContent();

// One Windows session: the block in shared memory, and which processes run.
struct ShareWorld {
    ShareWorld() { running.reserve(16); }
    void kill(const srxr::panel::PanelProcess& process);

    srxr::panel::PanelShareBlock block{};  // new shared memory is all zeros
    bool exists = false;                   // a launcher has created it
    bool createFails = false;
    bool openFails = false;  // it is there, but can't be opened
    std::vector<srxr::panel::PanelProcess> running;
};

// The block's 20 numbers, to see that nothing touched it.
std::vector<uint32_t> snapshot(const srxr::panel::PanelShareBlock& block);

class FakeShareOs : public srxr::panel::PanelShareOs
{
public:
    // The process runs from now on.
    FakeShareOs(ShareWorld& world, srxr::panel::PanelProcess self);

    srxr::panel::PanelShareBlock* createBlock(srxr::panel::PanelError& error) noexcept override;
    const srxr::panel::PanelShareBlock* openBlock(srxr::panel::PanelError& error) noexcept override;
    void closeBlock() noexcept override { mapped = false; }
    srxr::panel::PanelProcess currentProcess() noexcept override { return self; }
    bool watchProcess(const srxr::panel::PanelProcess& process, srxr::panel::PanelError& error) noexcept override;
    bool watchedProcessRunning() noexcept override;
    void stopWatching() noexcept override { watching = false; }

    ShareWorld& world;
    const srxr::panel::PanelProcess self;
    bool mapped = false;
    bool watching = false;
    srxr::panel::PanelProcess watched;
    int lookups = 0;        // openBlock calls
    int runningChecks = 0;  // watchedProcessRunning calls

private:
    bool runs(const srxr::panel::PanelProcess& process) const noexcept;
};

// What HeadsetPanel asked of its picture, and what the picture answers.
struct PictureScript {
    bool startSucceeds = true;
    srxr::panel::PictureStep prepareGives = srxr::panel::PictureStep::Done;
    srxr::panel::PictureStep copyGives = srxr::panel::PictureStep::Done;
    XrSwapchain swapchain = XR_NULL_HANDLE;

    int prepares = 0;
    int copies = 0;  // calls, whatever they gave
    int endsWithSession = 0;
    int endsWithoutSession = 0;
    int copiesWithoutPrepare = 0;            // against the rule in PanelPicture.h
    srxr::panel::PanelPictureSource source;  // of the last prepare
    srxr::panel::PanelPictureSession session;
    bool prepared = false;
};

class FakePicture : public srxr::panel::PanelPicture
{
public:
    explicit FakePicture(PictureScript& script) : s(script) {}
    bool startSession(const srxr::panel::PanelPictureSession& session, srxr::panel::PanelError& error) noexcept override;
    srxr::panel::PictureStep prepare(const srxr::panel::PanelPictureSource& source, srxr::panel::PanelError& error) noexcept override;
    srxr::panel::PictureStep copy(srxr::panel::PanelError& error) noexcept override;
    XrSwapchain swapchain() const noexcept override { return s.swapchain; }
    void dropTexture() noexcept override { s.prepared = false; }
    void endSession(bool sessionExists) noexcept override;

private:
    PictureScript& s;
};
}  // namespace panel_test
