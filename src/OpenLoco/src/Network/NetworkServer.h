#pragma once

#include "Network.h"
#include "NetworkBase.h"
#include "NetworkConnection.h"
#include "Socket.h"
#include <mutex>

namespace OpenLoco::Network
{
    class NetworkConnection;

    struct Client
    {
        client_id_t id{};
        std::unique_ptr<NetworkConnection> connection;
        std::string name;

        // Connection diagnostics, updated whenever a pong comes back.
        uint32_t rttMs{};
        uint32_t lastPongTime{};
        uint32_t lastReportedTick{};
        // Set at the first rng mismatch found in this client's pongs; cleared only when the
        // client pulls a fresh world - one report and one snapshot per desync.
        bool desyncReported{};
        // Pongs from before the last state transfer describe the client's old world.
        uint32_t ignorePongsBeforeTick{};
        // Centre of the client's main view, from its last pong.
        int32_t viewX{ -1 };
        int32_t viewY{ -1 };
        // The mod list offered to this client for the state request with this cookie.
        std::vector<ObjectHeader> offeredMods;
        uint32_t offeredModsCookie{};
    };

    struct ChatMessage
    {
        client_id_t sender;
        std::string message;
    };

    class NetworkServer : public NetworkBase
    {
    private:
        std::mutex _incomingConnectionsSync;
        std::mutex _chatMessageQueueSync;

        std::vector<std::unique_ptr<NetworkConnection>> _incomingConnections;
        std::vector<std::unique_ptr<Client>> _clients;
        std::queue<ChatMessage> _chatMessageQueue;
        client_id_t _nextClientId = 1;
        uint32_t _lastPing{};
        uint32_t _lastDiagLogTime{};
        uint32_t _gameCommandIndex{};
        // Index of the last command actually EXECUTED, as opposed to merely queued.
        uint32_t _executedGameCommandIndex{};
        std::queue<GameCommandPacket> _gameCommands;
        // Who sent each queued command, in step with _gameCommands. Both players share one
        // company, so the packet alone cannot say who sold a train - this can. Kept out of
        // the packet on purpose: it is only for the host's log and needs no protocol change.
        std::queue<client_id_t> _gameCommandOrigins;

        Client* findClient(const INetworkEndpoint& endpoint);
        void createNewClient(std::unique_ptr<NetworkConnection> conn, const ConnectPacket& packet);
        void onReceivePacketFromClient(Client& client, const Packet& packet);
        void onReceiveStateRequestPacket(Client& client, const RequestStatePacket& packet);
        void sendStateToClient(Client& client, uint32_t cookie);
        void onReceiveSendChatMessagePacket(Client& client, const SendChatMessage& packet);
        void onReceiveGameCommandPacket(Client& client, const GameCommandPacket& packet);
        void onReceivePongPacket(Client& client, const PongPacket& packet);
        void logDiagnostics();
        void removedTimedOutClients();
        void sendPings();
        void sendChatMessages();
        void processIncomingConnections();
        void processPackets();
        void updateClients();

        template<typename T>
        void sendPacketToAll(const T& packet)
        {
            for (auto& client : _clients)
            {
                client->connection->sendPacket(packet);
            }
        }

    protected:
        void onClose() override;
        void onReceivePacket(IUdpSocket& socket, std::unique_ptr<INetworkEndpoint> endpoint, const Packet& packet) override;
        void onUpdate() override;

    public:
        ~NetworkServer() override;

        void listen(const std::string& bind, port_t port);
        void sendChatMessage(std::string_view message) override;
        void sendGameCommand(uint32_t index, uint32_t tick, CompanyId company, const OpenLoco::GameCommands::registers& regs, uint32_t result, client_id_t sender);

        std::string describeOrigin(client_id_t origin) const;
        // origin: 0 = the host itself, otherwise the id of the client that sent the command.
        void queueGameCommand(CompanyId company, const OpenLoco::GameCommands::registers& regs, client_id_t origin = 0);
        // completedTick: the last finished tick; it is what every command run now is stamped with.
        void runGameCommands(uint32_t completedTick);

        // Worst round trip time over all connected clients, in milliseconds.
        uint32_t getWorstRttMs() const;

        // How many ticks the host is ahead of its slowest fully joined client.
        uint32_t getLeadTicks() const;
    };
}
