#include "DesyncGuard.h"
#include "Config.h"
#include "Environment.h"
#include "Entities/EntityManager.h"
#include "Logging.h"
#include "Map/TileManager.h"
#include "World/CompanyManager.h"
#include "Network.h"
#include "S5/S5.h"
#include "Scenario/ScenarioManager.h"
#include <OpenLoco/Platform/Platform.h>
#include <algorithm>
#include <array>
#include <deque>
#include <fmt/format.h>
#include <string>
#include <vector>

using namespace OpenLoco::Diagnostics;

namespace OpenLoco::Network::DesyncGuard
{
    namespace
    {
        struct HistoryEntry
        {
            uint32_t tick{};
            RngState rng{};
            bool valid{};
        };

        // A client is normally a handful of ticks behind; even on extra fast forward the
        // host may lead by at most 240 ticks (lead brake). 2048 ticks leave ample room.
        constexpr size_t kHistorySize = 2048;
        std::array<HistoryEntry, kHistorySize> _history{};

        struct WorldSumEntry
        {
            uint32_t tick{};
            WorldSum sum{};
            bool valid{};
        };
        // Same time span as _history.
        std::array<WorldSumEntry, kHistorySize / kWorldSumInterval> _worldSums{};
        std::optional<std::pair<uint32_t, WorldSum>> _latestWorldSum;

        // Has to lie beyond the host's lead brake, so that the client - always behind -
        // reaches the snapshot tick only after it has heard about it.
        constexpr uint32_t kSnapshotLeadTicks = 300;
        constexpr uint32_t kMinMsBetweenSnapshots = 30000;
        constexpr uint32_t kClientWaitForSnapshotMs = 15000;
        constexpr size_t kMaxAutoResyncs = 3;
        constexpr uint32_t kAutoResyncWindowMs = 10 * 60 * 1000;
        constexpr size_t kSnapshotFilesKept = 6;

        std::optional<uint32_t> _pendingSnapshotTick;
        bool _resyncAfterSnapshot = false;
        bool _resyncRequested = false;
        uint32_t _lastSnapshotRequestMs = 0;
        uint32_t _clientDetectedAtMs = 0;
        std::deque<uint32_t> _autoResyncTimesMs;
        uint32_t _snapshotCount = 0;
        uint32_t _autoResyncCount = 0;
    }

    uint32_t getSnapshotCount()
    {
        return _snapshotCount;
    }

    uint32_t getAutoResyncCount()
    {
        return _autoResyncCount;
    }

    static bool isHost()
    {
        return getNetworkStats().isServer;
    }

    void onTickEnd(uint32_t tick, uint32_t srand0, uint32_t srand1)
    {
        _history[tick % kHistorySize] = HistoryEntry{ tick, RngState{ srand0, srand1 }, true };

        if (tick % kWorldSumInterval == 0)
        {
            // A flat scan of the element array, about 1.4 MB - cheap enough every 32 ticks.
            const auto* company = CompanyManager::get(CompanyId(0));
            const WorldSum sum{
                World::TileManager::countRealElements(),
                company != nullptr ? company->cash.asInt64() : 0,
                EntityManager::getListCount(EntityManager::EntityListType::vehicleHead),
            };
            _worldSums[(tick / kWorldSumInterval) % _worldSums.size()] = WorldSumEntry{ tick, sum, true };
            _latestWorldSum = std::make_pair(tick, sum);
        }

        if (!_pendingSnapshotTick || tick < *_pendingSnapshotTick)
        {
            return;
        }

        const auto snapshotTick = *_pendingSnapshotTick;
        _pendingSnapshotTick.reset();

        // Not PathId::save: that is the folder the player last saved into (lastSavePath),
        // which put a client's snapshots into C:\Users\Default\desync.
        const auto directory = Platform::getUserDirectory() / "save" / "desync";
        Environment::autoCreateDirectory(directory);
        const auto path = directory / fmt::format("desync_{}_{}.SV5", snapshotTick, isHost() ? "host" : "client");
        const auto path8 = path.u8string();
        bool ok = false;
        try
        {
            ok = S5::exportGameStateToFile(path, S5::SaveFlags::isAutosave | S5::SaveFlags::noWindowClose);
        }
        catch (const std::exception& e)
        {
            Logging::error("DESYNC-SNAPSHOT: saving failed: {}", e.what());
        }
        _snapshotCount++;
        Logging::info("DESYNC-SNAPSHOT: tick={}{} ok={} file={}", snapshotTick,
            tick != snapshotTick ? fmt::format(" (late, taken at {})", tick) : std::string(), ok, path8.c_str());

        // Keep only the newest few; they are only useful right after the event.
        try
        {
            std::vector<fs::directory_entry> files;
            for (const auto& entry : fs::directory_iterator(directory))
            {
                if (entry.is_regular_file() && entry.path().extension() == ".SV5")
                {
                    files.push_back(entry);
                }
            }
            std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.last_write_time() > b.last_write_time(); });
            for (size_t i = kSnapshotFilesKept; i < files.size(); i++)
            {
                fs::remove(files[i].path());
            }
        }
        catch (const std::exception&)
        {
        }

        if (!isHost() && _resyncAfterSnapshot)
        {
            // Not from inside the tick: the resync replaces the world.
            _resyncRequested = true;
        }
        _resyncAfterSnapshot = false;
    }

    std::optional<RngState> lookup(uint32_t tick)
    {
        const auto& entry = _history[tick % kHistorySize];
        if (!entry.valid || entry.tick != tick)
        {
            return std::nullopt;
        }
        return entry.rng;
    }

    std::optional<WorldSum> lookupWorldSum(uint32_t tick)
    {
        const auto& entry = _worldSums[(tick / kWorldSumInterval) % _worldSums.size()];
        if (!entry.valid || entry.tick != tick)
        {
            return std::nullopt;
        }
        return entry.sum;
    }

    std::optional<std::pair<uint32_t, WorldSum>> latestWorldSum()
    {
        return _latestWorldSum;
    }

    void reset()
    {
        _history.fill(HistoryEntry{});
        _worldSums.fill(WorldSumEntry{});
        _latestWorldSum.reset();
        _pendingSnapshotTick.reset();
        _resyncAfterSnapshot = false;
        _resyncRequested = false;
        _clientDetectedAtMs = 0;
    }

    void requestSnapshotAsHost(std::string_view reason)
    {
        const auto now = Platform::getTime();
        if (_pendingSnapshotTick || (_lastSnapshotRequestMs != 0 && now - _lastSnapshotRequestMs < kMinMsBetweenSnapshots))
        {
            Logging::info("DESYNC-SNAPSHOT: not scheduling another one yet ({})", reason);
            return;
        }
        _lastSnapshotRequestMs = now;
        const auto tick = ScenarioManager::getScenarioTicks() + kSnapshotLeadTicks;
        _pendingSnapshotTick = tick;
        Logging::info("DESYNC-SNAPSHOT: host schedules snapshot at tick {} ({})", tick, reason);
        Network::sendChatMessage(fmt::format("SYS SNAPSHOT {}", tick));
    }

    void onDesyncDetectedAsClient(uint32_t tick)
    {
        if (_clientDetectedAtMs != 0)
        {
            return;
        }
        _clientDetectedAtMs = std::max<uint32_t>(1, Platform::getTime());
        Network::sendChatMessage(fmt::format("SYS DESYNC {}", tick));
    }

    bool onChatMessage(std::string_view message)
    {
        constexpr std::string_view kPrefix = "SYS ";
        if (message.substr(0, kPrefix.size()) != kPrefix)
        {
            return false;
        }
        const auto rest = message.substr(kPrefix.size());
        const auto space = rest.find(' ');
        const auto verb = rest.substr(0, space);
        const auto argument = space == std::string_view::npos ? std::string_view{} : rest.substr(space + 1);

        // The server echoes every message to everyone, the sender included, so each side
        // only reacts to the verbs meant for it.
        if (isHost() && verb == "DESYNC")
        {
            requestSnapshotAsHost(fmt::format("client reported a desync at tick {}", argument));
        }
        else if (!isHost() && verb == "SNAPSHOT" && !argument.empty())
        {
            try
            {
                _pendingSnapshotTick = static_cast<uint32_t>(std::stoul(std::string(argument)));
                _resyncAfterSnapshot = Config::get().mpAutoResync;
                _clientDetectedAtMs = 0;
                Logging::info("DESYNC-SNAPSHOT: host asked for a snapshot at tick {}", *_pendingSnapshotTick);
            }
            catch (const std::exception&)
            {
            }
        }
        return true;
    }

    static void autoResync(std::string_view why)
    {
        if (!Config::get().mpAutoResync || !Network::canRequestResync())
        {
            return;
        }
        const auto now = Platform::getTime();
        while (!_autoResyncTimesMs.empty() && now - _autoResyncTimesMs.front() > kAutoResyncWindowMs)
        {
            _autoResyncTimesMs.pop_front();
        }
        if (_autoResyncTimesMs.size() >= kMaxAutoResyncs)
        {
            // Something keeps pulling the worlds apart. Resyncing in a loop would only hide
            // it; leave the red DESYNC display up so the players notice.
            Logging::warn("AUTO-RESYNC: suppressed, already {} automatic resyncs in the last 10 minutes ({})",
                _autoResyncTimesMs.size(), why);
            return;
        }
        _autoResyncTimesMs.push_back(now);
        _autoResyncCount++;
        Logging::info("AUTO-RESYNC: requesting a fresh world from the host ({})", why);
        Network::requestResync();
    }

    void update()
    {
        if (isHost())
        {
            return;
        }
        if (_resyncRequested)
        {
            _resyncRequested = false;
            autoResync("after desync snapshot");
        }
        else if (_clientDetectedAtMs != 0 && !_pendingSnapshotTick
                 && Platform::getTime() - _clientDetectedAtMs > kClientWaitForSnapshotMs)
        {
            // The host never answered with a snapshot tick (older host build?) - resync anyway.
            _clientDetectedAtMs = 0;
            autoResync("host did not schedule a snapshot");
        }
    }
}
