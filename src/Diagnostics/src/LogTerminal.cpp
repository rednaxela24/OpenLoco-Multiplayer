#include "OpenLoco/Diagnostics/LogTerminal.h"
#include <OpenLoco/Platform/Platform.h>
#include <fmt/chrono.h>
#include <fmt/color.h>
#include <fmt/format.h>
#ifdef _WIN32
#include <io.h>
#endif

namespace OpenLoco::Diagnostics::Logging
{
    static constexpr auto kColourInfo = fmt::fg(fmt::color::light_gray);
    static constexpr auto kColourWarning = fmt::fg(fmt::color::yellow);
    static constexpr auto kColourError = fmt::fg(fmt::color::red);
    static constexpr auto kColourVerbose = fmt::fg(fmt::color::gray);

    LogTerminal::LogTerminal()
    {
        _vt100Enabled = Platform::enableVT100TerminalMode();
    }

    static FILE* getOutputStream(Level level)
    {
        switch (level)
        {
            case Level::info:
            case Level::warning:
            case Level::verbose:
                return stdout;
            case Level::error:
                return stderr;
            default:
                break;
        }
        return stdout;
    }

    static fmt::text_style getTextStyle(Level level)
    {
        fmt::text_style textStyle{};
        switch (level)
        {
            case Level::info:
                textStyle |= kColourInfo;
                break;
            case Level::warning:
                textStyle |= kColourWarning;
                break;
            case Level::error:
                textStyle |= kColourError;
                break;
            case Level::verbose:
                textStyle |= kColourVerbose;
                break;
            default:
                break;
        }
        return textStyle;
    }

    void LogTerminal::print(Level level, std::string_view message)
    {
        if (!passesLevelFilter(level))
        {
            return;
        }

        std::string timestamp;
        if (getWriteTimestamps())
        {
            auto now = std::chrono::system_clock::now();
            timestamp = fmt::format("[{:%Y-%m-%d %H:%M:%S}] ", std::chrono::floor<std::chrono::seconds>(now));
        }

        const int intendSize = getIntendSize();

        // Multiplayer edition (v4.10): OpenLoco.exe is a Windows program without a console
        // now (OpenLoco-Konsole.exe has one). Without a console stdout is not a valid file and
        // fmt::print throws "cannot write to file: bad file descriptor" - which ended the game
        // at its first log line. The log file has its own sink; the terminal just goes quiet
        // after the first failed write.
        // Checked up front, so the usual case (no console) does not even throw once.
        static bool terminalBroken = []() {
#ifdef _WIN32
            const int fd = _fileno(stdout);
            return fd < 0 || _get_osfhandle(fd) < 0;
#else
            return false;
#endif
        }();
        if (terminalBroken)
        {
            return;
        }
        try
        {
            if (_vt100Enabled)
            {
                fmt::print(getOutputStream(level), getTextStyle(level), "{}{:>{}}\n", timestamp, message, intendSize);
            }
            else
            {
                fmt::print(getOutputStream(level), "{}{}{:<{}}\n", timestamp, getLevelPrefix(level), message, intendSize);
            }
        }
        catch (...)
        {
            terminalBroken = true;
        }
    }

}
