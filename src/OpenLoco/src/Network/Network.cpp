#include "Network.h"
#include "CommandLine.h"
#include "Config.h"
#include "GameCommands/GameCommands.h"
#include "GameState.h"
#include "Graphics/Gfx.h"
#include "Localisation/StringIds.h"
#include "Logging.h"
#include "Ui/WindowManager.h"
#include "NetworkClient.h"
#include "NetworkServer.h"
#include "Scenario/ScenarioManager.h"
#include "SceneManager.h"
#include "DesyncGuard.h"
#include "SelfTest.h"
#include "Socket.h"
#include "Map/TileManager.h"
#include "Ui/Window.h"
#include "Viewport.hpp"
#include "World/CompanyManager.h"
#include <OpenLoco/Platform/Platform.h>
#include <cassert>
#include <cstdio>
#include <fmt/format.h>
#include <optional>
#include <stdexcept>

using namespace OpenLoco::Diagnostics;

namespace OpenLoco::Network
{
    enum class NetworkMode
    {
        none,
        server,
        client
    };

    static NetworkMode _mode;
    static std::unique_ptr<NetworkServer> _server;
    static std::unique_ptr<NetworkClient> _client;

    // Multiplayer edition: purely local conveniences, never part of the game state.
    static std::deque<ChatLine> _chatHistory;
    static std::optional<World::Pos2> _lastMapPing;
    // The marker in the main view: the last ping in either direction, for this long.
    static constexpr uint32_t kMapPingMarkerMs = 15000;
    static std::optional<World::Pos2> _mapPingMarkerPos;
    static bool _mapPingMarkerOwn = false;
    static uint32_t _mapPingMarkerSinceMs = 0;

    static void setMapPingMarker(const World::Pos2& pos, bool own)
    {
        _mapPingMarkerPos = pos;
        _mapPingMarkerOwn = own;
        _mapPingMarkerSinceMs = Platform::getTime();
    }
    static std::optional<World::Pos2> _partnerCamera;

    static void addChatLine(bool own, std::string_view text)
    {
        // The packet text may carry its terminating zero(s); they are not part of the line.
        while (!text.empty() && text.back() == '\0')
        {
            text.remove_suffix(1);
        }
        if (text.empty())
        {
            return;
        }
        _chatHistory.push_back(ChatLine{ own, std::string(text) });
        while (_chatHistory.size() > 100)
        {
            _chatHistory.pop_front();
        }
        Ui::WindowManager::invalidate(Ui::WindowType::chat);
    }

    const std::deque<ChatLine>& getChatHistory()
    {
        return _chatHistory;
    }

    static void centreMainViewOn(const World::Pos2& pos)
    {
        auto* main = Ui::WindowManager::getMainWindow();
        if (main == nullptr || !World::drawableCoords(pos))
        {
            return;
        }
        const auto height = World::TileManager::getHeight(pos).landHeight;
        main->viewportCentreOnTile(World::Pos3(pos.x, pos.y, height));
    }

    void sendMapPing(int32_t x, int32_t y)
    {
        Logging::info("MAP-PING: sent ({}, {})", x, y);
        setMapPingMarker(World::Pos2(static_cast<coord_t>(x), static_cast<coord_t>(y)), true);
        sendChatMessage(fmt::format("SYS MAPPING {} {}", x, y));
        Ui::Windows::Error::openChatMessage("", StringIds::map_ping_sent);
    }

    bool hasMapPing()
    {
        return _lastMapPing.has_value();
    }

    std::optional<MapPingMarker> getMapPingMarker()
    {
        if (!_mapPingMarkerPos)
        {
            return std::nullopt;
        }
        const auto age = Platform::getTime() - _mapPingMarkerSinceMs;
        if (age > kMapPingMarkerMs)
        {
            return std::nullopt;
        }
        return MapPingMarker{ _mapPingMarkerPos->x, _mapPingMarkerPos->y, _mapPingMarkerOwn, age };
    }

    void jumpToLastMapPing()
    {
        if (_lastMapPing)
        {
            centreMainViewOn(*_lastMapPing);
        }
    }

    void getLocalCamera(int32_t& x, int32_t& y)
    {
        x = -1;
        y = -1;
        auto* main = Ui::WindowManager::getMainWindow();
        if (main == nullptr || main->viewports[0] == nullptr)
        {
            return;
        }
        const auto pos = main->viewports[0]->getCentreMapPosition();
        x = pos.x;
        y = pos.y;
    }

    void setPartnerCamera(int32_t x, int32_t y)
    {
        if (x < 0 || y < 0)
        {
            return;
        }
        _partnerCamera = World::Pos2(static_cast<coord_t>(x), static_cast<coord_t>(y));
    }

    bool hasPartnerCamera()
    {
        return _partnerCamera.has_value();
    }

    void jumpToPartnerCamera()
    {
        if (_partnerCamera)
        {
            Logging::info("CAMERA-JUMP: to the other player's view at ({}, {})", _partnerCamera->x, _partnerCamera->y);
            centreMainViewOn(*_partnerCamera);
        }
    }

    static NetworkBase* getServerOrClient()
    {
        switch (_mode)
        {
            case NetworkMode::server:
                return _server.get();
            case NetworkMode::client:
                return _client.get();
            default:
                return nullptr;
        }
    }

    void openServer()
    {
        assert(_mode == NetworkMode::none);

        try
        {
            const auto& cmdlineOptions = getCommandLineOptions();
            auto& bind = cmdlineOptions.bind;
            auto port = cmdlineOptions.port.value_or(kDefaultPort);

            _server = std::make_unique<NetworkServer>();
            _server->listen(bind, port);

            _mode = NetworkMode::server;
            SceneManager::addSceneFlags(SceneManager::Flags::networked);
            SceneManager::addSceneFlags(SceneManager::Flags::networkHost);

            Gfx::invalidateScreen();
        }
        catch (...)
        {
            _server = nullptr;
            throw;
        }
    }

    bool joinServer(std::string_view host)
    {
        return joinServer(host, kDefaultPort);
    }

    bool joinServer(std::string_view host, port_t port)
    {
        assert(_mode == NetworkMode::none);

        try
        {
            _client = std::make_unique<NetworkClient>();
            _client->connect(host, port);
            _mode = NetworkMode::client;
            return true;
        }
        catch (...)
        {
            _client = nullptr;
            throw;
        }
    }

    void close()
    {
        _server = nullptr;
        _client = nullptr;
        _mode = NetworkMode::none;
    }

    // Set when the host announced that it is leaving. Acted on in update(), never inside the
    // packet handler that delivered it: closing there would destroy the client object while
    // one of its own member functions is still running.
    static bool _hostLeft = false;

    void leave(std::string_view reason)
    {
        if (_mode == NetworkMode::none)
        {
            return;
        }
        Logging::info("NET-BYE: leaving the network game ({})", reason);
        sendChatMessage("SYS BYE");
        if (_mode == NetworkMode::server && _server != nullptr)
        {
            // The server only queues chat messages; flush the queue once so the BYE goes out
            // before the socket closes. Best effort - if it is lost the client still notices
            // through the normal 15 s timeout.
            _server->update();
        }
        close();
        SceneManager::removeSceneFlags(SceneManager::Flags::networked);
        SceneManager::removeSceneFlags(SceneManager::Flags::networkHost);
    }

    void update()
    {
        auto serverOrClient = getServerOrClient();
        if (serverOrClient != nullptr)
        {
            serverOrClient->update();
            if (serverOrClient->isClosed())
            {
                close();
            }
        }

        if (_hostLeft)
        {
            _hostLeft = false;
            if (_mode == NetworkMode::client)
            {
                // The world stays as it is and becomes a single player game: the player can
                // keep looking at it or save it, instead of being thrown out mid-sentence.
                Logging::info("NET-BYE: the host left the game, continuing offline");
                close();
                SceneManager::removeSceneFlags(SceneManager::Flags::networked);
                Ui::Windows::Error::open(StringIds::error_the_other_player_has_exited_the_game);
            }
        }
    }

    void sendChatMessage(std::string_view message)
    {
        auto serverOrClient = getServerOrClient();
        if (serverOrClient != nullptr)
        {
            serverOrClient->sendChatMessage(message);
            if (!message.starts_with("SYS ") && !message.starts_with("SELFTEST "))
            {
                addChatLine(true, message);
            }
        }
    }

    void receiveChatMessage(client_id_t client, std::string_view message)
    {
        Logging::info("Player #{}: {}", static_cast<int>(client), message);
        if (message == "SYS BYE")
        {
            // Client side: the host (sender 0) is gone. The server removes a leaving client
            // itself in NetworkServer::sendChatMessages.
            if (_mode == NetworkMode::client && client == 0)
            {
                _hostLeft = true;
            }
            return;
        }
        // The server relays every line to all clients, the writer included, and the host also
        // hears its own lines (sender 0). With two players, "from the other one" is simply:
        // on the host anything not from 0, on the client anything from 0.
        const bool fromOtherPlayer = (_mode == NetworkMode::server && client != 0)
            || (_mode == NetworkMode::client && client == 0);

        // Map ping: a spot on the map the other player wants us to look at. Travels as a chat
        // control line like the desync messages, so it needs no packet of its own.
        if (message.starts_with("SYS MAPPING "))
        {
            int x = -1;
            int y = -1;
            const std::string line(message);
            if (fromOtherPlayer && std::sscanf(line.c_str(), "SYS MAPPING %d %d", &x, &y) == 2 && x >= 0 && y >= 0)
            {
                _lastMapPing = World::Pos2(static_cast<coord_t>(x), static_cast<coord_t>(y));
                setMapPingMarker(*_lastMapPing, false);
                Logging::info("MAP-PING: received ({}, {}) from player #{}", x, y, static_cast<int>(client));
                Ui::Windows::Error::openChatMessage("", StringIds::map_ping_received);
            }
            return;
        }

        if (DesyncGuard::onChatMessage(message))
        {
            return;
        }
        SelfTest::onChatMessage(message);

        // Machine-to-machine traffic shares the chat channel; players never typed it.
        if (message.starts_with("SYS ") || message.starts_with("SELFTEST "))
        {
            return;
        }
        // Until v3.7 the line only went into the log above and the other player never saw it.
        if (fromOtherPlayer && !message.empty())
        {
            Logging::info("CHAT-SHOWN: from player #{}", static_cast<int>(client));
            addChatLine(false, message);
            Ui::Windows::Error::openChatMessage(message);
        }
    }

    void onTickEnd(uint32_t tick)
    {
        if (_mode == NetworkMode::none)
        {
            return;
        }
        const auto& rng = getGameState().rng;
        DesyncGuard::onTickEnd(tick, rng.srand_0(), rng.srand_1());
        if (_mode == NetworkMode::client && _client != nullptr)
        {
            _client->onTickEnd(tick);
        }
    }

    void queueGameCommand(CompanyId company, const OpenLoco::GameCommands::registers& regs)
    {
        // TEMP debug code
        if (regs.esi == 73)
        {
            return;
        }

        if (_mode == NetworkMode::server)
        {
            _server->queueGameCommand(company, regs);
        }
        else
        {
            _client->sendGameCommand(company, regs);
        }
    }

    bool shouldProcessTick(uint32_t tick)
    {
        if (_mode == NetworkMode::client)
        {
            return _client->shouldProcessTick(tick);
        }
        else
        {
            return true;
        }
    }

    void processGameCommands(uint32_t tick)
    {
        switch (_mode)
        {
            case NetworkMode::none:
                break;
            case NetworkMode::server:
                _server->runGameCommands(tick);
                break;
            case NetworkMode::client:
                _client->runGameCommandsForTick(tick);
                break;
        }
    }

    bool isConnected()
    {
        switch (_mode)
        {
            default:
            case NetworkMode::none:
                return false;
            case NetworkMode::server:
                return true;
            case NetworkMode::client:
                return _client->getStatus() == NetworkClientStatus::connected;
        }
    }

    uint32_t getServerTick()
    {
        if (_mode == NetworkMode::client)
        {
            return _client->getLocalTick();
        }
        return ScenarioManager::getScenarioTicks();
    }

    uint32_t getHostLeadTicks()
    {
        if (_mode != NetworkMode::server)
        {
            return 0;
        }
        return _server->getLeadTicks();
    }

    bool canRequestResync()
    {
        return _mode == NetworkMode::client && _client != nullptr
            && _client->getStatus() == NetworkClientStatus::connected;
    }

    void requestResync()
    {
        if (!canRequestResync())
        {
            return;
        }
        _client->requestResync();
    }

    NetworkStats getNetworkStats()
    {
        NetworkStats stats{};
        switch (_mode)
        {
            case NetworkMode::none:
                break;
            case NetworkMode::server:
                stats.isNetworked = true;
                stats.isServer = true;
                stats.rttMs = _server->getWorstRttMs();
                break;
            case NetworkMode::client:
                stats.isNetworked = _client->getStatus() == NetworkClientStatus::connected;
                stats.rttMs = _client->getRttMs();
                stats.tickLag = _client->getTickLag();
                stats.msSinceLastPing = _client->getMsSinceLastPing();
                stats.desynced = _client->isDesynced();
                break;
        }
        return stats;
    }
}
