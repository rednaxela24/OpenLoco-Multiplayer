#pragma once

#include <filesystem>
#include "Types.hpp"
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace OpenLoco::GameCommands
{
    struct registers;
}

namespace OpenLoco::Network
{
    using client_id_t = uint32_t;
    using port_t = uint16_t;

    constexpr port_t kDefaultPort = 11754;
    constexpr uint16_t kMaxPacketSize = 4096;
    // Bumped to 2: PingPacket gained timestamp/rttMs and PongPacket was added.
    // Bumped to 4: a game command stamped T now runs after tick T finished on every instance
    // (it used to run at the start of T). Mixing versions would desync on the first command.
    // Bumped to 5: boats use a whole-water route search (VehicleHead.cpp::findWaterRoute), so
    // a v4 and a v5 instance move boats differently and would desync on the first boat turn.
    // Bumped to 6: joining negotiates which mods to send (ModListPacket, RequestStatePacket
    // phase 1) - a v5 host would never answer the new request and a v5 client never ask.
    // Bumped to 7: world checksum and camera position in ping/pong, sender in every
    // GameCommandPacket. Older builds would misread the larger packets.
    // Bumped to 8 (v4.0): the simulation changed in ways a v7 build would not follow - AI
    // clearance no longer tripped by previews (TileClearance.cpp), station removal lowers the
    // track/road by the right amount, headquarters benefits, grocery brands for food plants (all removed in V1.0).
    // Bumped to 9 (v4.5): the headquarters costs a hundred times the original price instead of
    // four times - a v8 build would compute a different cost for the same command.
    // Bumped to 10 (v4.6): the headquarters has a fixed price plus site costs and from level 3
    // a monthly upkeep - a v9 build would charge differently for the same command and month.
    // Bumped to 11 (v4.7): the AI's look for a station site in a town at the map edge reads a
    // clamped square now - a v10 build could judge such a site differently.
    // Bumped to 12 (v4.8): changeLoan carries the autopay box (ChangeLoan.h) - a v11 build
    // would ignore it and only one machine would repay the loan.
    // Bumped to 13: order copies without a source clear the route (command since removed).
    // Bumped to 14: order delete carries the order's content and order delete/up/down
    // refuse offsets that do not start an order - a v13 build would act on them.
    // Bumped to 15: previews no longer block farm fences or crashed cars, and preview
    // vehicles leave the road alone - a v14 build would still diverge on them.
    // Bumped to 16 (public V1.0): back to the original game rules - no headquarters
    // benefits, grocery brands, multiplayer starting cash or extra order commands. The
    // private v4.x builds (network 8-15) simulate differently and must not connect.
    constexpr uint16_t kNetworkVersion = 16;

    void openServer();
    bool joinServer(std::string_view host);
    bool joinServer(std::string_view host, port_t port);
    void close();
    void update();

    // Leave a running network game on purpose: tells the other side ("SYS BYE") so it does
    // not wait for us until the 15 s timeout, then closes. No-op when not networked.
    void leave(std::string_view reason);

    void sendChatMessage(std::string_view message);
    void receiveChatMessage(client_id_t client, std::string_view message);

    // Chat lines the players typed (no SYS/SELFTEST traffic), newest last, at most 100.
    struct ChatLine
    {
        bool own{};
        std::string text;
    };
    const std::deque<ChatLine>& getChatHistory();

    // Map ping (Ctrl+click on the map): marks a spot for the other player.
    void sendMapPing(int32_t x, int32_t y);
    bool hasMapPing();
    void jumpToLastMapPing();

    // The spot the last ping (sent or received) points at, while it is fresh enough to be
    // marked in the main view. Purely local; the main window draws it, nothing else reads it.
    struct MapPingMarker
    {
        int32_t x;
        int32_t y;
        bool own;
        uint32_t ageMs;
    };
    std::optional<MapPingMarker> getMapPingMarker();

    // Camera of this instance's main view (world x/y, -1/-1 without one), sent in ping/pong,
    // and the other player's last known one.
    void getLocalCamera(int32_t& x, int32_t& y);
    void setPartnerCamera(int32_t x, int32_t y);
    bool hasPartnerCamera();
    void jumpToPartnerCamera();

    // Packs the newest logs and desync snapshots of this machine into a zip under
    // %AppData%\OpenLoco\desync-reports and shows it in Explorer (DesyncReport.cpp).
    void createDesyncReport();
    // Opens the Explorer with this file (or folder) selected. Windows only, else nothing.
    void revealInExplorer(const std::filesystem::path& path);

    void queueGameCommand(CompanyId company, const OpenLoco::GameCommands::registers& regs);

    // End of every simulated tick: rng history for desync detection (DesyncGuard).
    void onTickEnd(uint32_t tick);
    bool shouldProcessTick(uint32_t tick);
    void processGameCommands(uint32_t tick);

    /**
     * Whether the game state is networked.
     * This will return false if the client is still receiving the map from the server.
     */
    bool isConnected();

    /**
     * Gets the current tick the server is on.
     */
    uint32_t getServerTick();

    /**
     * Connection quality information for the network status display and the NET-DIAG log.
     */
    struct NetworkStats
    {
        bool isNetworked{};
        bool isServer{};
        // Round trip time in milliseconds. On the server this is the worst RTT over all
        // connected clients, on the client it is the value the server last reported.
        uint32_t rttMs{};
        // How many ticks this instance is behind the server. Always 0 on the server.
        int32_t tickLag{};
        // Milliseconds since the last ping was exchanged.
        uint32_t msSinceLastPing{};
        // Set once the rng state of client and server disagreed on the same tick.
        bool desynced{};
    };

    NetworkStats getNetworkStats();

    /**
     * How many ticks the host is running ahead of its slowest client.
     * Returns 0 when not hosting, or while no client has finished joining.
     */
    uint32_t getHostLeadTicks();

    /**
     * True when this instance can ask for a fresh copy of the world, i.e. it is a connected
     * client. The host is the authority and has nothing to resynchronise against.
     */
    bool canRequestResync();

    /**
     * Discard this instance's world and pull the server's current state instead. The game
     * keeps running while the transfer is in flight; once it arrives the world is replaced
     * wholesale, exactly as when joining.
     */
    void requestResync();
}
