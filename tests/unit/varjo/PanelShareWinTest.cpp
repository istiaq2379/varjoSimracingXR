// UT-38 HeadsetPanel, the Windows side of the shared block (IF-12, SR-19, SR-11): names,
// shared memory and the launcher's process. Written from PanelShareWin.h. Every block here
// has a name ending in this test's process id, so a launcher that is running is never met.

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

#include "HeadsetPanelTestSupport.hpp"
#include "PanelShareWin.h"

#include <memory>
#include <string>

namespace
{
using namespace srxr::panel;
using namespace panel_test;

std::wstring uniqueSuffix()
{
    static int count = 0;
    return L".UT38." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++count);
}

// A process that never runs its first instruction, and ends when told.
class IdleProcess
{
public:
    IdleProcess()
    {
        wchar_t command[] = L"cmd.exe /c exit";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &m_info)) return;
        FILETIME created{}, ended{}, kernel{}, user{};
        GetProcessTimes(m_info.hProcess, &created, &ended, &kernel, &user);
        process.pid = m_info.dwProcessId;
        process.startTime = (static_cast<uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }
    ~IdleProcess()
    {
        end();
        if (m_info.hThread != nullptr) CloseHandle(m_info.hThread);
        if (m_info.hProcess != nullptr) CloseHandle(m_info.hProcess);
    }
    IdleProcess(const IdleProcess&) = delete;
    IdleProcess& operator=(const IdleProcess&) = delete;
    void end()
    {
        if (m_info.hProcess == nullptr) return;
        TerminateProcess(m_info.hProcess, 0);
        WaitForSingleObject(m_info.hProcess, 10000);
    }
    PanelProcess process;

private:
    PROCESS_INFORMATION m_info{};
};

class PanelShareWin : public ::testing::Test
{
protected:
    void SetUp() override
    {
        PanelError error;
        launcherOs = makeWindowsPanelShareOs(error, suffix.c_str());
        ASSERT_TRUE(launcherOs != nullptr) << error.text;
        gameOs = makeWindowsPanelShareOs(error, suffix.c_str());
        ASSERT_TRUE(gameOs != nullptr) << error.text;
        ASSERT_TRUE(panelUserSid(sid, error)) << error.text;
        PanelName name;
        ASSERT_TRUE(panelBlockName(sid, name));
        blockName = name.text + suffix;
    }
    const std::wstring suffix = uniqueSuffix();
    std::unique_ptr<PanelShareOs> launcherOs, gameOs;
    PanelName sid;
    std::wstring blockName;
};
}  // namespace

TEST_F(PanelShareWin, UT38_NamesAreTheDocumentedOnes)
{
    EXPECT_EQ(0u, std::wstring(sid.text).find(L"S-1-"));
    PanelName name;
    ASSERT_TRUE(panelBlockName(sid, name));
    EXPECT_TRUE(std::wstring(L"Local\\SimRacingXR.HeadsetPanel.") + sid.text == name.text);
    ASSERT_TRUE(panelTextureName(sid, 4294967295u, 17, name));
    EXPECT_TRUE(std::wstring(L"Local\\SimRacingXR.HeadsetPanel.Texture.") + sid.text + L".4294967295.17" == name.text);

    PanelName longSid;
    for (size_t i = 0; i + 1 < kPanelNameChars; ++i) longSid.text[i] = L'1';
    EXPECT_FALSE(panelBlockName(longSid, name));
    EXPECT_FALSE(panelTextureName(longSid, 1, 1, name));
}

TEST_F(PanelShareWin, UT38_PublishedStateArrivesThroughRealSharedMemory)
{
    PanelShareReader reader(*gameOs, 0);
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(0)) << reader.error();

    PanelShareWriter writer(*launcherOs);
    PanelError error;
    ASSERT_TRUE(writer.start(error)) << error.text;
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(1));
    PanelContent content = goodContent();
    content.open = true;
    ASSERT_TRUE(writer.publish(content, error)) << error.text;
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(2)) << reader.error();
    EXPECT_EQ(GetCurrentProcessId(), reader.state().launcher.pid);
    EXPECT_EQ(content.widthPixels, reader.state().content.widthPixels);
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(3)) << "this process runs: " << reader.error();

    writer.stop();
    EXPECT_NE(PanelShareStatus::Ready, reader.read(4));
}

TEST_F(PanelShareWin, UT38_BlockIsReadOnlyForTheLayerAndForThisUserOnly)
{
    PanelError error;
    EXPECT_TRUE(gameOs->openBlock(error) == nullptr);
    EXPECT_STREQ("", error.text) << "no launcher is no error";
    PanelShareBlock* written = launcherOs->createBlock(error);
    ASSERT_TRUE(written != nullptr) << error.text;
    EXPECT_EQ(0u, written->magic.load()) << "new shared memory says no launcher";
    const PanelShareBlock* read = gameOs->openBlock(error);
    ASSERT_TRUE(read != nullptr) << error.text;
    MEMORY_BASIC_INFORMATION memory{};
    ASSERT_NE(0u, VirtualQuery(read, &memory, sizeof(memory)));
    EXPECT_EQ(static_cast<DWORD>(PAGE_READONLY), memory.Protect);
    EXPECT_GE(memory.RegionSize, kPanelMappingBytes);

    const HANDLE mapping = OpenFileMappingW(READ_CONTROL, FALSE, blockName.c_str());
    ASSERT_TRUE(mapping != nullptr) << GetLastError();
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    ASSERT_EQ(static_cast<DWORD>(ERROR_SUCCESS),
        GetSecurityInfo(mapping, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &descriptor));
    ASSERT_TRUE(dacl != nullptr) << "open to everyone";
    PSID user = nullptr;
    ASSERT_TRUE(ConvertStringSidToSidW(sid.text, &user));
    EXPECT_GT(dacl->AceCount, 0);
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void* ace = nullptr;
        ASSERT_TRUE(GetAce(dacl, i, &ace));
        ASSERT_EQ(ACCESS_ALLOWED_ACE_TYPE, static_cast<ACE_HEADER*>(ace)->AceType);
        EXPECT_TRUE(EqualSid(user, &static_cast<ACCESS_ALLOWED_ACE*>(ace)->SidStart)) << "access for someone else";
    }
    LocalFree(user);
    LocalFree(descriptor);
    CloseHandle(mapping);
    gameOs->closeBlock();
    launcherOs->closeBlock();
    gameOs->closeBlock();  // safe without one
}

TEST_F(PanelShareWin, UT38_AnotherObjectUnderTheNameIsReported)
{
    const HANDLE squatter = CreateEventW(nullptr, TRUE, FALSE, blockName.c_str());
    ASSERT_TRUE(squatter != nullptr);
    PanelError writeError, readError;
    EXPECT_TRUE(launcherOs->createBlock(writeError) == nullptr);
    EXPECT_STRNE("", writeError.text);
    EXPECT_TRUE(gameOs->openBlock(readError) == nullptr);
    EXPECT_STRNE("", readError.text) << "there is something, but it can't be opened";
    CloseHandle(squatter);
}

TEST_F(PanelShareWin, UT38_WatchesOneProcessByIdAndStartTime)
{
    IdleProcess other;
    ASSERT_NE(0u, other.process.pid);
    PanelError error;
    EXPECT_FALSE(gameOs->watchedProcessRunning());
    ASSERT_TRUE(gameOs->watchProcess(other.process, error)) << error.text;
    EXPECT_TRUE(gameOs->watchedProcessRunning());

    PanelProcess reused = other.process;
    ++reused.startTime;
    EXPECT_FALSE(gameOs->watchProcess(reused, error));
    EXPECT_STRNE("", error.text);

    ASSERT_TRUE(gameOs->watchProcess(other.process, error)) << error.text;
    other.end();
    EXPECT_FALSE(gameOs->watchedProcessRunning());
    EXPECT_FALSE(gameOs->watchProcess(other.process, error)) << "it has ended";
    EXPECT_FALSE(gameOs->watchProcess(PanelProcess{0, 0}, error));

    ASSERT_TRUE(gameOs->watchProcess(gameOs->currentProcess(), error)) << error.text;
    EXPECT_TRUE(gameOs->watchedProcessRunning());
    gameOs->stopWatching();
    EXPECT_FALSE(gameOs->watchedProcessRunning());
}

TEST_F(PanelShareWin, UT38_EndedLauncherStopsTheMenuAndANewOneTakesOver)
{
    // The block as another launcher process left it, with the menu open.
    IdleProcess launcher;
    ASSERT_NE(0u, launcher.process.pid);
    PanelError error;
    PanelShareWriter writer(*launcherOs);
    ASSERT_TRUE(writer.start(error)) << error.text;
    PanelContent content = goodContent();
    content.open = true;
    ASSERT_TRUE(writer.publish(content, error)) << error.text;
    auto helper = makeWindowsPanelShareOs(error, suffix.c_str());
    ASSERT_TRUE(helper != nullptr) << error.text;
    PanelShareBlock* block = helper->createBlock(error);
    ASSERT_TRUE(block != nullptr) << error.text;
    block->launcherPid = launcher.process.pid;
    block->launcherStartLow = static_cast<uint32_t>(launcher.process.startTime);
    block->launcherStartHigh = static_cast<uint32_t>(launcher.process.startTime >> 32);
    block->sequence += 2;

    PanelShareReader reader(*gameOs, 0);
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0)) << reader.error();
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(1)) << reader.error();

    auto secondOs = makeWindowsPanelShareOs(error, suffix.c_str());
    ASSERT_TRUE(secondOs != nullptr) << error.text;
    PanelShareWriter second(*secondOs);
    EXPECT_FALSE(second.start(error)) << "the other launcher still runs";

    launcher.end();
    EXPECT_EQ(PanelShareStatus::Stopped, reader.read(2));
    EXPECT_NE(PanelShareStatus::Ready, reader.read(3));
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(content, error)) << error.text;
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(4)) << reader.error();
    helper->closeBlock();
}

TEST_F(PanelShareWin, UT38_LookingForALauncherDoesntAllocate)
{
    PanelShareReader reader(*gameOs, 0);
    startCountingAllocations();
    for (int64_t t = 0; t < 100; ++t) reader.read(t);
    EXPECT_EQ(0u, stopCountingAllocations());
}
