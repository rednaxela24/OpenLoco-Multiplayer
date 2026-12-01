// Multiplayer edition: "Create desync report" in the network menu.
//
// Every desync so far was found by comparing the logs of both machines and the two desync
// snapshots. Collecting them meant explaining to a friend where %AppData% is and which of a
// dozen files to send (and a messenger once renamed a snapshot to .txt). This packs
// the newest logs and snapshots of this machine into one zip next to them.
//
// The zip is written by hand with "stored" entries (no compression) and zlib's crc32: logs are
// small, snapshots are compressed already, and a zip library is not part of the build.

#include "Localisation/StringIds.h"
#include "Logging.h"
#include "Network.h"
#include "MultiplayerVersion.h"
#include "Ui/WindowManager.h"
#include <OpenLoco/Platform/Platform.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fmt/format.h>
#include <fstream>
#include <string>
#include <vector>
#include <zlib.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// windows.h first, shellapi.h needs its types.
#include <shellapi.h>
#endif

using namespace OpenLoco::Diagnostics;

namespace OpenLoco::Network
{
    namespace
    {
        struct ZipEntry
        {
            std::string name;
            uint32_t crc{};
            uint32_t size{};
            uint32_t offset{};
        };

        void put16(std::vector<uint8_t>& out, uint16_t v)
        {
            out.push_back(static_cast<uint8_t>(v & 0xFF));
            out.push_back(static_cast<uint8_t>(v >> 8));
        }

        void put32(std::vector<uint8_t>& out, uint32_t v)
        {
            put16(out, static_cast<uint16_t>(v & 0xFFFF));
            put16(out, static_cast<uint16_t>(v >> 16));
        }

        bool readFile(const fs::path& path, std::vector<uint8_t>& data)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in)
            {
                return false;
            }
            data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            return true;
        }

        std::vector<fs::path> newestFiles(const fs::path& dir, std::string_view extension, size_t count)
        {
            std::vector<fs::directory_entry> files;
            std::error_code ec;
            if (!fs::is_directory(dir, ec))
            {
                return {};
            }
            for (const auto& entry : fs::directory_iterator(dir, ec))
            {
                if (entry.is_regular_file() && entry.path().extension().u8string() == extension)
                {
                    files.push_back(entry);
                }
            }
            std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.last_write_time() > b.last_write_time(); });
            std::vector<fs::path> result;
            for (size_t i = 0; i < files.size() && i < count; i++)
            {
                result.push_back(files[i].path());
            }
            return result;
        }

        // Writes a zip with "stored" entries. Plain ASCII names, no directories.
        bool writeZip(const fs::path& zipPath, const std::vector<std::pair<std::string, std::vector<uint8_t>>>& files)
        {
            std::vector<uint8_t> out;
            std::vector<ZipEntry> entries;
            for (const auto& [name, data] : files)
            {
                ZipEntry entry;
                entry.name = name;
                entry.size = static_cast<uint32_t>(data.size());
                entry.crc = static_cast<uint32_t>(crc32(0L, data.data(), static_cast<uInt>(data.size())));
                entry.offset = static_cast<uint32_t>(out.size());

                put32(out, 0x04034b50); // local file header
                put16(out, 20);         // version needed
                put16(out, 0);          // flags
                put16(out, 0);          // method: stored
                put16(out, 0);          // time
                put16(out, 0x21);       // date (1980-01-01)
                put32(out, entry.crc);
                put32(out, entry.size);
                put32(out, entry.size);
                put16(out, static_cast<uint16_t>(name.size()));
                put16(out, 0);
                out.insert(out.end(), name.begin(), name.end());
                out.insert(out.end(), data.begin(), data.end());
                entries.push_back(entry);
            }

            const auto centralStart = static_cast<uint32_t>(out.size());
            for (const auto& entry : entries)
            {
                put32(out, 0x02014b50); // central directory header
                put16(out, 20);         // version made by
                put16(out, 20);         // version needed
                put16(out, 0);
                put16(out, 0);
                put16(out, 0);
                put16(out, 0x21);
                put32(out, entry.crc);
                put32(out, entry.size);
                put32(out, entry.size);
                put16(out, static_cast<uint16_t>(entry.name.size()));
                put16(out, 0); // extra
                put16(out, 0); // comment
                put16(out, 0); // disk
                put16(out, 0); // internal attributes
                put32(out, 0); // external attributes
                put32(out, entry.offset);
                out.insert(out.end(), entry.name.begin(), entry.name.end());
            }
            const auto centralSize = static_cast<uint32_t>(out.size()) - centralStart;

            put32(out, 0x06054b50); // end of central directory
            put16(out, 0);
            put16(out, 0);
            put16(out, static_cast<uint16_t>(entries.size()));
            put16(out, static_cast<uint16_t>(entries.size()));
            put32(out, centralSize);
            put32(out, centralStart);
            put16(out, 0);

            std::ofstream file(zipPath, std::ios::binary);
            if (!file)
            {
                return false;
            }
            file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
            return static_cast<bool>(file);
        }

        void showInExplorer([[maybe_unused]] const fs::path& path)
        {
#ifdef _WIN32
            const auto args = L"/select,\"" + path.wstring() + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
#endif
        }
    }

    void revealInExplorer(const std::filesystem::path& path)
    {
        showInExplorer(path);
    }

    void createDesyncReport()
    {
        const auto userDir = Platform::getUserDirectory();
        std::vector<std::pair<std::string, std::vector<uint8_t>>> files;

        // The current log is still being written; it is read as far as it is flushed, which
        // is enough - the interesting part lies in the past.
        // v4.10 ("Export all logs"): the players asked for one button that gathers everything
        // - so the last six logs and every desync snapshot of the last day (up to ten), not
        // just the newest two. Both players press it and send the zip.
        for (const auto& path : newestFiles(userDir / "logs", ".log", 6))
        {
            std::vector<uint8_t> data;
            if (readFile(path, data))
            {
                files.emplace_back(path.filename().u8string(), std::move(data));
            }
        }
        for (const auto& path : newestFiles(userDir / "save" / "desync", ".SV5", 10))
        {
            std::error_code ec;
            const auto age = fs::file_time_type::clock::now() - fs::last_write_time(path, ec);
            if (ec || age > std::chrono::hours(24))
            {
                continue;
            }
            std::vector<uint8_t> data;
            if (readFile(path, data))
            {
                files.emplace_back(path.filename().u8string(), std::move(data));
            }
        }

        const auto now = std::time(nullptr);
        char stamp[32]{};
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
        const auto info = fmt::format("Desync report {}\nMultiplayer version {} (network version {})\nRole: {}\nFiles: {}\n",
            stamp, kMultiplayerVersion, kNetworkVersion, getNetworkStats().isServer ? "host" : "client", files.size());
        files.emplace(files.begin(), "info.txt", std::vector<uint8_t>(info.begin(), info.end()));

        const auto dir = userDir / "desync-reports";
        std::error_code ec;
        fs::create_directories(dir, ec);
        const auto zipPath = dir / fmt::format("desync_report_{}_{}.zip", stamp, getNetworkStats().isServer ? "host" : "client");

        bool ok = false;
        try
        {
            ok = writeZip(zipPath, files);
        }
        catch (const std::exception& e)
        {
            Logging::error("DESYNC-REPORT: {}", e.what());
        }

        if (!ok)
        {
            Logging::error("DESYNC-REPORT: could not write {}", zipPath.u8string());
            Ui::Windows::Error::open(StringIds::desync_report_failed);
            return;
        }
        Logging::info("DESYNC-REPORT: {} file(s) packed into {}", files.size(), zipPath.u8string());
        Ui::Windows::Error::openChatMessage(zipPath.filename().u8string(), StringIds::desync_report_saved);
        showInExplorer(zipPath);
    }
}
