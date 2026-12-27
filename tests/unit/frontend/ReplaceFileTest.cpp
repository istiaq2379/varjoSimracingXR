// UT-31 LauncherLogic, the launcher's way of replacing a file the layer watches:
// WinUtil's replaceFile on real files, while another handle has the target open.
// Windows only.

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "FileAccess.h"
#include "WinUtil.h"

namespace
{
namespace fs = std::filesystem;
using srxr::frontend::writeFileAtomic;
using srxr::frontend::win::replaceFile;

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;  // as the layer opens it

class LauncherReplaceFile : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_dir = fs::temp_directory_path() / ("srxr-replace-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
        fs::create_directories(m_dir);
        m_file = m_dir / "mask-switches.cfg";
    }
    void TearDown() override
    {
        std::error_code ignored;
        fs::remove_all(m_dir, ignored);
    }

    bool write(const std::string& text) { return writeFileAtomic(m_file, text, replaceFile, m_error); }
    std::string content() const
    {
        std::ifstream in(m_file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
    HANDLE openForReading(DWORD share) const
    {
        return CreateFileW(m_file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    }

    fs::path m_dir;
    fs::path m_file;
    std::string m_error;
};
}  // namespace

TEST_F(LauncherReplaceFile, UT31_WritesANewFileAndReplacesAnOldOne)
{
    ASSERT_TRUE(write("cabin = off\n")) << m_error;
    EXPECT_EQ("cabin = off\n", content());
    ASSERT_TRUE(write("wheel = off\n")) << m_error;
    EXPECT_EQ("wheel = off\n", content());
    EXPECT_FALSE(fs::exists(m_dir / "mask-switches.cfg.tmp"));
}

TEST_F(LauncherReplaceFile, UT31_WorksAllTheTimeTheLayerHasTheFileOpen)
{
    ASSERT_TRUE(write("cabin = off\n")) << m_error;
    const HANDLE layer = openForReading(kShareAll);
    ASSERT_NE(INVALID_HANDLE_VALUE, layer);
    // The handle stays open, so trying again can't be what makes this work.
    const bool replaced = write("wheel = off\n");
    const std::string now = content();
    CloseHandle(layer);
    EXPECT_TRUE(replaced) << m_error;
    EXPECT_EQ("wheel = off\n", now);
}

TEST_F(LauncherReplaceFile, UT31_AFileHeldWithoutDeleteSharingKeepsItsTextAndGivesAnError)
{
    ASSERT_TRUE(write("cabin = off\n")) << m_error;
    const HANDLE other = openForReading(FILE_SHARE_READ);
    ASSERT_NE(INVALID_HANDLE_VALUE, other);
    const bool replaced = write("wheel = off\n");
    CloseHandle(other);
    EXPECT_FALSE(replaced);
    EXPECT_FALSE(m_error.empty());
    EXPECT_EQ("cabin = off\n", content());
    EXPECT_FALSE(fs::exists(m_dir / "mask-switches.cfg.tmp"));
}
