#pragma once

#include "Network.h"
#include "NetworkBase.h"
#include "Socket.h"
#include <cstdint>
#include <list>
#include <span>
#include <vector>

namespace OpenLoco::Network
{
    class NetworkConnection;

    enum class NetworkClientStatus
    {
        none,
        connecting,
        connectedSuccessfully,
        waitingForState,
        connected,
        closed,
    };

    class NetworkClient : public NetworkBase
    {
    private:
        std::unique_ptr<INetworkEndpoint> _serverEndpoint;
        std::unique_ptr<NetworkConnection> _serverConnection;
        NetworkClientStatus _status{};
        uint32_t _timeout{};
        uint32_t _localGameCommandIndex;
        uint32_t _serverGameCommandIndex;
        uint32_t _localTick;
        uint32_t _serverTick;

        // Connection diagnostics
        uint32_t _lastPingTime{};   // Platform::getTime() when the last ping arrived
        uint32_t _rttMs{};          // round trip time as last measured by the server
        uint32_t _lastDiagLogTime{};
        uint32_t _packetsSinceDiag{};
        bool _desynced{};

        // Server rng samples (from pings) for ticks this client has not reached yet. They
        // are checked against the local history once it gets there (see DesyncGuard.h).
        struct ServerRngSample
        {
            uint32_t tick;
            uint32_t srand0;
            uint32_t srand1;
        };
        std::vector<ServerRngSample> _pendingRngSamples;
        void checkServerRngSample(const ServerRngSample& sample);
        // Set from the moment a resync is asked for until the fresh state has been applied.
        // While it is set the client neither executes replicated commands nor advances its
        // tick: both would act on a world that is about to be thrown away, and the commands
        // would then be missing from the world that replaces it.
        bool _resyncPending{};
        // Set by processFullState: log the imported world once, before its first command runs.
        bool _logImportedState{};
        // Platform::getTime() at which a pending resync is given up on.
        uint32_t _resyncTimeout{};
        std::list<GameCommandPacket> _receivedGameCommands;

        struct ReceivedChunk
        {
            uint32_t offset{};
            std::vector<uint8_t> data;
        };

        uint32_t _requestStateCookie{};
        uint32_t _requestStateTotalSize{};
        // When the current state request went out, for the NET-XFER line on arrival.
        uint32_t _requestStateStartTime{};
        uint16_t _requestStateNumChunks{};
        std::vector<ReceivedChunk> _requestStateChunksReceived;
        uint32_t _requestStateReceivedBytes{};
        uint32_t _requestStateReceivedChunks{};

        void onCancel();
        void processReceivedPackets();
        bool hasTimedOut() const;
        void onReceivePacketFromServer(const Packet& packet);
        void processFullState(std::span<uint8_t const> data);
        void updateLocalTick();

        void initStatus(std::string_view text);
        void setStatus(std::string_view text);
        void clearStatus();
        void endStatus(std::string_view text);

        void sendConnectPacket();
        void sendRequestStatePacket();

        void receiveConnectionResponsePacket(const ConnectResponsePacket& response);
        void receiveRequestStateResponsePacket(const RequestStateResponse& response);
        void receiveRequestStateResponseChunkPacket(const RequestStateResponseChunk& responseChunk);
        void receiveModListPacket(const ModListPacket& packet);
        void receiveChatMessagePacket(const ReceiveChatMessage& packet);
        void receivePingPacket(const PingPacket& packet);
        void sendPongPacket(const PingPacket& ping);
        void receiveGameCommandPacket(const GameCommandPacket& packet);

    protected:
        void onClose() override;
        void onUpdate() override;
        void onReceivePacket(IUdpSocket& socket, std::unique_ptr<INetworkEndpoint> endpoint, const Packet& packet) override;

    public:
        ~NetworkClient() override;

        NetworkClientStatus getStatus() const;
        uint32_t getLocalTick() const;

        uint32_t getRttMs() const;
        int32_t getTickLag() const;
        uint32_t getMsSinceLastPing() const;
        bool isDesynced() const;

        // End of every simulated tick: check server samples that were waiting for this tick.
        void onTickEnd(uint32_t tick);

        // Throw away this instance's world and ask the server for a fresh copy of its own.
        // Reuses the join handshake, which already does exactly this - the only difference
        // is that the game is running while it happens.
        void requestResync();

        void connect(std::string_view host, port_t port);
        void sendChatMessage(std::string_view message) override;
        void sendGameCommand(CompanyId company, const OpenLoco::GameCommands::registers& regs);

        bool shouldProcessTick(uint32_t tick) const;
        void runGameCommandsForTick(uint32_t tick);
    };
}
