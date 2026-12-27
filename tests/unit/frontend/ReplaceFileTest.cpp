// UT-31 LauncherLogic, the launcher's way of replacing a file the layer watches:
// WinUtil's replaceFile on real files, while another handle has the target open.
// Windows only. Also UT-02: the config loader's readFileFromDisk while that replaces the file.

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "ConfigLoader.h"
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

// With the new content not surely on the disk, a power cut could leave the name without it.
TEST_F(LauncherReplaceFile, UT31_ATempFileThatCantBeFlushedKeepsTheOldFileAndGivesAnError)
{
    const fs::path from = m_dir / "new.tmp";
    for (const bool readOnly : {false, true}) {
        SCOPED_TRACE(readOnly ? "read-only" : "open elsewhere, without write sharing");
        ASSERT_TRUE(write("cabin = off\n")) << m_error;
        std::ofstream(from, std::ios::binary | std::ios::trunc) << "wheel = off\n";
        HANDLE other = INVALID_HANDLE_VALUE;
        if (readOnly) {
            ASSERT_NE(FALSE, SetFileAttributesW(from.c_str(), FILE_ATTRIBUTE_READONLY));
        } else {
            other = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            ASSERT_NE(INVALID_HANDLE_VALUE, other);
        }
        std::string error;
        EXPECT_FALSE(replaceFile(from, m_file, error));
        EXPECT_FALSE(error.empty());
        EXPECT_EQ("cabin = off\n", content());
        if (other != INVALID_HANDLE_VALUE) CloseHandle(other);
        SetFileAttributesW(from.c_str(), FILE_ATTRIBUTE_NORMAL);
        EXPECT_TRUE(replaceFile(from, m_file, error)) << error;
        EXPECT_EQ("wheel = off\n", content());
    }
}

TEST_F(LauncherReplaceFile, UT31_AMissingTempFileKeepsTheOldFileAndGivesAnError)
{
    ASSERT_TRUE(write("cabin = off\n")) << m_error;
    std::string error;
    EXPECT_FALSE(replaceFile(m_dir / "nothing.tmp", m_file, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ("cabin = off\n", content());
}

// The layer reads rig.json over and over while the launcher replaces it: neither may fail,
// and what is read is one of the texts, whole.
TEST_F(LauncherReplaceFile, UT02_ReadFileFromDiskWhileTheFileIsBeingReplaced)
{
    namespace cfg = srxr::config;
    constexpr std::size_t kBytes = 900000;  // long enough that a read is often under way
    ASSERT_TRUE(write(std::string(kBytes, 'a'))) << m_error;
    std::atomic<bool> stop{false};
    std::atomic<int> reads{0}, failed{0}, mixed{0};
    std::thread layer([&] {
        while (!stop) {
            const cfg::FileRead r = cfg::readFileFromDisk(m_file);
            if (r.status != cfg::FileRead::Status::Ok) {
                ++failed;
            } else if (r.text.size() != kBytes || r.text.find_first_not_of(r.text[0]) != std::string::npos) {
                ++mixed;
            }
            ++reads;
        }
    });
    int refused = 0;
    std::string error;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    for (int i = 1; i <= 200 || (reads < 100 && std::chrono::steady_clock::now() < deadline); ++i) {
        if (!write(std::string(kBytes, static_cast<char>('a' + i % 26)))) {
            ++refused;
            error = m_error;
        }
    }
    stop = true;
    layer.join();
    EXPECT_GE(reads, 100);
    EXPECT_EQ(0, refused) << error;
    EXPECT_EQ(0, failed);
    EXPECT_EQ(0, mixed);
}

// The same without replaceFile's second and third try, which can hide a reader in the way:
// replacing starts with opening the file for deleting, and that must work during any read.
TEST_F(LauncherReplaceFile, UT02_ReadFileFromDiskIsNeverInTheWayOfReplacingTheFile)
{
    ASSERT_TRUE(write(std::string(900000, 'a'))) << m_error;
    std::atomic<bool> stop{false};
    std::atomic<int> reads{0}, failed{0};
    std::thread layer([&] {
        while (!stop) {
            if (srxr::config::readFileFromDisk(m_file).status != srxr::config::FileRead::Status::Ok) ++failed;
            ++reads;
        }
    });
    int refused = 0;
    DWORD code = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    for (int i = 0; i < 2000 || (reads < 100 && std::chrono::steady_clock::now() < deadline); ++i) {
        const HANDLE replacing = CreateFileW(m_file.c_str(), DELETE, kShareAll, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (replacing == INVALID_HANDLE_VALUE) {
            ++refused;
            code = GetLastError();
        } else {
            CloseHandle(replacing);
        }
    }
    stop = true;
    layer.join();
    EXPECT_GE(reads, 100);
    EXPECT_EQ(0, refused) << "Windows error " << code;
    EXPECT_EQ(0, failed);
}
