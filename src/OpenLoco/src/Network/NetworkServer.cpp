#include "NetworkServer.h"
#include "DesyncGuard.h"
#include "GameCommands/GameCommands.h"
#include "GameState.h"
#include "Localisation/StringIds.h"
#include "Logging.h"
#include "Map/TileManager.h"
#include "Message.h"
#include "Objects/ObjectManager.h"
#include "MessageManager.h"
#include "NetworkConnection.h"
#include "S5/S5.h"
#include "Scenario/ScenarioManager.h"
#include "SceneManager.h"
#include "Ui/WindowManager.h"
#include "Vehicles/OrderManager.h"
#include "Vehicles/VehicleManager.h"
#include "World/CompanyManager.h"
#include <OpenLoco/Core/Exception.hpp>
#include <OpenLoco/Core/MemoryStream.h>
#include <OpenLoco/Platform/Platform.h>
#include <OpenLoco/Utility/String.hpp>
#include <algorithm>
#include <cstdio>
#include <fmt/format.h>
#include <span>
#include <string>

using namespace OpenLoco;
using namespace OpenLoco::Network;
using namespace OpenLoco::Diagnostics;

constexpr uint32_t kPingInterval = 30;

NetworkServer::~NetworkServer()
{
    close();
}

void NetworkServer::listen(const std::string& bind, port_t port)
{
    // IPv4
    try
    {
        auto socket4 = Socket::createUdp();
        socket4->listen(Protocol::ipv4, bind, port);
        _sockets.push_back(std::move(socket4));
    }
    catch (...)
    {
    }

    // IPv6
    try
    {
        auto socket6 = Socket::createUdp();
        socket6->listen(Protocol::ipv6, bind, port);
        _sockets.push_back(std::move(socket6));
    }
    catch (...)
    {
    }

    if (_sockets.empty())
    {
        throw Exception::RuntimeError("Unable to listen on " + bind + ", port " + std::to_string(port));
    }

    beginReceivePacketLoop();

    SceneManager::addSceneFlags(SceneManager::Flags::networked);
    SceneManager::addSceneFlags(SceneManager::Flags::networkHost);

    Logging::info("Server opened");
    for (const auto& socket : _sockets)
    {
        auto ipAddress = socket->getIpAddress();
        if (socket->getProtocol() == Protocol::ipv6)
        {
            ipAddress = '[' + ipAddress + ']';
        }
        Logging::info("Listening for incoming connections on {}:{}...", ipAddress.c_str(), port);
    }
}

void NetworkServer::onClose()
{
    SceneManager::removeSceneFlags(SceneManager::Flags::networked);
    SceneManager::removeSceneFlags(SceneManager::Flags::networkHost);
    Logging::info("Server closed");
}

Client* NetworkServer::findClient(const INetworkEndpoint& endpoint)
{
    for (auto& client : _clients)
    {
        if (client->connection->getEndpoint().equals(endpoint))
        {
            return client.get();
        }
    }
    return nullptr;
}

void NetworkServer::createNewClient(std::unique_ptr<NetworkConnection> conn, const ConnectPacket& packet)
{
    // Reject mismatched protocol versions up front. Without this check a client built from
    // a different revision is accepted and then silently misreads every packet, which looks
    // like a desync or a random crash instead of the version mismatch it actually is.
    if (packet.version != kNetworkVersion)
    {
        Logging::info("Rejected client '{}': network version {} does not match server version {}",
            Utility::nullTerminatedView(packet.name), packet.version, kNetworkVersion);

        ConnectResponsePacket response;
        response.result = ConnectionResult::error;
        std::snprintf(response.message, sizeof(response.message),
            "Network version mismatch: server is %u, client is %u. Both sides need the same build.",
            kNetworkVersion, packet.version);
        conn->sendPacket(response);
        return;
    }

    auto newClient = std::make_unique<Client>();
    newClient->id = _nextClientId++;
    newClient->connection = std::move(conn);
    newClient->name = Utility::nullTerminatedView(packet.name);
    Logging::info("NET-NAME: client #{} joined as '{}'", static_cast<int>(newClient->id), newClient->name);
    _clients.push_back(std::move(newClient));

    auto& newClientPtr = *_clients.back();

    ConnectResponsePacket response;
    response.result = ConnectionResult::success;
    newClientPtr.connection->sendPacket(response);

    Logging::info("Accepted new client: {}", newClientPtr.name);
}

void NetworkServer::onReceivePacket(IUdpSocket& socket, std::unique_ptr<INetworkEndpoint> endpoint, const Packet& packet)
{
    auto client = findClient(*endpoint);
    if (client == nullptr)
    {
        auto connectPacket = packet.as<PacketKind::connect, ConnectPacket>();
        if (connectPacket != nullptr)
        {
            auto conn = std::make_unique<NetworkConnection>(&socket, std::move(endpoint));
            conn->receivePacket(packet);

            std::unique_lock<std::mutex> lk(_incomingConnectionsSync);
            _incomingConnections.push_back(std::move(conn));
        }
    }
    else
    {
        client->connection->receivePacket(packet);
    }
}

void NetworkServer::onReceivePacketFromClient(Client& client, const Packet& packet)
{
    switch (packet.header.kind)
    {
        case PacketKind::requestState:
            if (packet.header.dataSize >= sizeof(RequestStatePacket))
            {
                onReceiveStateRequestPacket(client, *packet.cast<RequestStatePacket>());
            }
            break;
        case PacketKind::sendChatMessage:
            onReceiveSendChatMessagePacket(client, *packet.cast<SendChatMessage>());
            break;
        case PacketKind::gameCommand:
            onReceiveGameCommandPacket(client, *packet.cast<GameCommandPacket>());
            break;
        case PacketKind::pong:
            onReceivePongPacket(client, *packet.cast<PongPacket>());
            break;
        default:
            break;
    }
}

void NetworkServer::onReceiveStateRequestPacket(Client& client, const RequestStatePacket& request)
{
    // Mods used to travel in full with every join and every resync. In the fourth internet
    // game 71 mods went over each time although the client had 66 of them already; the join
    // took over two minutes. Now the client first learns which mods the world uses and says
    // which ones it lacks, and only those get packed.
    if (request.phase == 0)
    {
        std::vector<ObjectHeader> mods;
        for (const auto& header : ObjectManager::getHeaders())
        {
            if (!header.isEmpty() && !header.isVanilla())
            {
                mods.push_back(header);
            }
        }
        if (mods.empty() || mods.size() > kMaxModListEntries)
        {
            Logging::info("NET-MODS: client #{} gets the world with {} mod(s) packed in full{}", client.id, mods.size(),
                mods.size() > kMaxModListEntries ? " (too many for a mod list)" : "");
            sendStateToClient(client, request.cookie);
            return;
        }

        ModListPacket list;
        list.cookie = request.cookie;
        list.count = static_cast<uint16_t>(mods.size());
        std::copy(mods.begin(), mods.end(), list.headers);
        client.offeredMods = std::move(mods);
        client.offeredModsCookie = request.cookie;
        Logging::info("NET-MODS: offering client #{} the list of {} mod(s) the world uses", client.id, list.count);
        client.connection->sendPacket(list);
        return;
    }

    if (request.cookie != client.offeredModsCookie || client.offeredMods.empty())
    {
        Logging::warn("NET-MODS: client #{} answered a mod list we did not send (cookie {:08X}), ignoring", client.id, request.cookie);
        return;
    }

    std::vector<ObjectHeader> clientHas;
    size_t missing = 0;
    for (size_t i = 0; i < client.offeredMods.size(); i++)
    {
        const bool isMissing = i < request.count && (request.missing[i / 8] & (1U << (i % 8))) != 0;
        if (isMissing)
        {
            missing++;
        }
        else
        {
            clientHas.push_back(client.offeredMods[i]);
        }
    }
    Logging::info("NET-MODS: client #{} lacks {} of {} mod(s), packing only those", client.id, missing, client.offeredMods.size());
    client.offeredMods.clear();
    client.offeredModsCookie = 0;
    S5::setObjectsNotToPack(std::move(clientHas));
    sendStateToClient(client, request.cookie);
}

void NetworkServer::sendStateToClient(Client& client, uint32_t cookie)
{
    constexpr uint16_t kChunkSize = 4000;

    // From here on the client gets this world. Its pongs only count again once they report
    // a tick from it - until the transfer is done it still answers from the old one.
    client.desyncReported = false;
    client.ignorePongsBeforeTick = getGameState().scenarioTicks;

    // Dump S5 data to stream
    // Mods (custom objects) travel with the world: the client installs them on import, so a
    // friend without the mod files can still join a game that uses them.
    MemoryStream ms;
    S5::exportGameStateToFile(ms, S5::SaveFlags::noWindowClose | S5::SaveFlags::packCustomObjects);

    // Append extra state.
    //
    // This must be the last EXECUTED index, not the last queued one. _gameCommandIndex is
    // bumped the moment a command is queued, but the queue is only drained inside the tick
    // - while this snapshot is taken outside it. Handing the queued index to a joining
    // client told it "you already have everything up to N", when the exported world did not
    // contain the still pending commands at all. The client then skipped them forever: it
    // was missing buildings the host had, and its balance stayed off by their cost for the
    // rest of the game. Commands still in the queue are broadcast to the new client anyway
    // once they run, so counting only what is actually in the snapshot is both correct and
    // sufficient.
    ExtraState extra;
    extra.gameCommandIndex = _executedGameCommandIndex;
    extra.tick = ScenarioManager::getScenarioTicks();
    ms.write(&extra, sizeof(extra));

    // The client logs the same figures right after its import (RESYNC-IMPORTED). In the fourth
    // internet game the first command after a resync failed on the client because a track
    // piece the host had was missing - either the transfer lost something, or the two worlds
    // parted again within the 54 ticks before that command. These two lines tell which.
    Logging::info("RESYNC-EXPORT: client #{} tick={} idx={} els={} money={} bytes={}",
        client.id, extra.tick, extra.gameCommandIndex, World::TileManager::countRealElements(),
        CompanyManager::get(CompanyId(0))->cash.asInt64(), ms.getLength());

    RequestStateResponse response;
    response.cookie = cookie;
    response.totalSize = static_cast<uint32_t>(ms.getLength());
    response.numChunks = static_cast<uint16_t>((ms.getLength() + (kChunkSize - 1)) / kChunkSize);
    client.connection->sendPacket(response);

    uint32_t offset = 0;
    uint32_t remaining = response.totalSize;
    uint16_t index = 0;
    while (index < response.numChunks)
    {
        RequestStateResponseChunk chunk;
        chunk.cookie = cookie;
        chunk.index = index;
        chunk.offset = offset;
        chunk.dataSize = std::min<uint32_t>(kChunkSize, remaining - offset);
        std::memcpy(chunk.data, reinterpret_cast<const uint8_t*>(ms.data()) + offset, chunk.dataSize);

        client.connection->sendPacket(chunk);

        offset += chunk.dataSize;
        index++;
    }
}

void NetworkServer::onReceiveSendChatMessagePacket(Client& client, const SendChatMessage& packet)
{
    std::unique_lock<std::mutex> lk(_chatMessageQueueSync);
    _chatMessageQueue.push({ client.id, std::string(packet.getText()) });
}

void NetworkServer::onReceiveGameCommandPacket(Client& client, const GameCommandPacket& packet)
{
    queueGameCommand(packet.company, packet.regs, client.id);
}

// Host side: tell the host player in the usual newspaper style that the other player is
// gone - before, only the log said so and the host wondered why nothing happened any more.
// The news goes into the game state on the host alone. That is safe because the player it
// is about has already been removed; whoever joins later receives the whole state anyway.
static void postPlayerLeftNews(const std::string& name, bool timedOut)
{
    if (!SceneManager::isPlayMode())
    {
        return;
    }
    const auto company = CompanyManager::getSecondaryPlayerId();
    if (company == CompanyId::null || CompanyManager::get(company) == nullptr)
    {
        Logging::info("NET-BYE: no news for '{}' - no second player company", name);
        return;
    }
    MessageManager::post(MessageType::multiplayerPlayerLeft, CompanyId::null, enumValue(company), timedOut ? 1 : 0);
    Logging::info("NET-BYE: news posted - '{}' (company {}) {}", name, enumValue(company), timedOut ? "timed out" : "left");
}

void NetworkServer::removedTimedOutClients()
{
    for (auto it = _clients.begin(); it != _clients.end();)
    {
        auto& client = *it;
        if (client->connection->hasTimedOut())
        {
            Logging::info("Client timed out: {}", client->name);
            const auto name = client->name;
            it = _clients.erase(it);
            postPlayerLeftNews(name, true);
        }
        else
        {
            it++;
        }
    }

    _clients.erase(
        std::remove_if(_clients.begin(), _clients.end(), [](const std::unique_ptr<Client>& client) { return client->connection->hasTimedOut(); }), _clients.end());
}

void NetworkServer::sendPings()
{
    auto now = Platform::getTime();
    if (now - _lastPing > kPingInterval)
    {
        _lastPing = now;

        auto& gameState = getGameState();

        PingPacket packet;
        packet.gameCommandIndex = _gameCommandIndex;
        packet.tick = gameState.scenarioTicks;
        packet.srand0 = gameState.rng.srand_0();
        packet.srand1 = gameState.rng.srand_1();
        // The rng as it was at the END of that tick - which is what the client's history
        // holds. Commands the host ran since (paused, lead brake) already moved the live rng
        // and turned every such ping into a false desync alarm.
        if (const auto atTickEnd = DesyncGuard::lookup(packet.tick))
        {
            packet.srand0 = atTickEnd->srand0;
            packet.srand1 = atTickEnd->srand1;
        }
        packet.timestamp = now;
        getLocalCamera(packet.viewX, packet.viewY);
        for (auto& client : _clients)
        {
            // Every client gets told its own measured latency so it can display it.
            packet.rttMs = client->rttMs;
            client->connection->sendPacket(packet);
        }
    }
}

void NetworkServer::sendChatMessages()
{
    // Take the waiting messages out under the lock, but handle them without it. Handling a
    // message may send one: the desync guard answers "SYS DESYNC" with "SYS SNAPSHOT", and
    // sendChatMessage() takes this same lock. Holding it here made the host throw "resource
    // deadlock would occur" and stop - found by the self test's deliberate desync.
    std::queue<ChatMessage> messages;
    {
        std::unique_lock<std::mutex> lk(_chatMessageQueueSync);
        std::swap(messages, _chatMessageQueue);
    }
    while (!messages.empty())
    {
        const auto& message = messages.front();

        // A client leaving on purpose. Drop it right away: until it is gone the host keeps
        // holding back its own ticks for it (lead brake) and would freeze for the full
        // connection timeout.
        if (message.sender != 0 && message.message == "SYS BYE")
        {
            for (auto it = _clients.begin(); it != _clients.end(); ++it)
            {
                if ((*it)->id == message.sender)
                {
                    Logging::info("NET-BYE: client #{} '{}' left the game", (*it)->id, (*it)->name);
                    const auto name = (*it)->name;
                    _clients.erase(it);
                    postPlayerLeftNews(name, false);
                    break;
                }
            }
            messages.pop();
            continue;
        }

        Network::receiveChatMessage(message.sender, message.message);

        ReceiveChatMessage packet;
        packet.sender = message.sender;
        packet.length = static_cast<uint16_t>(message.message.size() + 1);
        std::memcpy(packet.text, message.message.data(), message.message.size());
        sendPacketToAll(packet);

        messages.pop();
    }
}

void NetworkServer::processIncomingConnections()
{
    std::unique_lock<std::mutex> lk(_incomingConnectionsSync);
    for (auto& conn : _incomingConnections)
    {
        // The connect packet should be the first one
        while (auto packet = conn->takeNextPacket())
        {
            if (auto connectPacket = packet->as<PacketKind::connect, ConnectPacket>())
            {
                createNewClient(std::move(conn), *connectPacket);
                break;
            }
        }
    }

    _incomingConnections.clear();
}

void NetworkServer::processPackets()
{
    for (auto& client : _clients)
    {
        while (auto packet = client->connection->takeNextPacket())
        {
            onReceivePacketFromClient(*client, *packet);
        }
    }
}

void NetworkServer::onUpdate()
{
    processIncomingConnections();
    processPackets();
    updateClients();
    sendChatMessages();
    sendPings();
    removedTimedOutClients();
    logDiagnostics();
}

void NetworkServer::onReceivePongPacket(Client& client, const PongPacket& packet)
{
    const auto now = Platform::getTime();

    // The timestamp was minted by us and echoed back untouched, so the difference is the
    // full round trip. Guard against a client returning something we never sent.
    if (packet.timestamp != 0 && now >= packet.timestamp)
    {
        client.rttMs = now - packet.timestamp;
    }
    client.lastPongTime = now;
    client.lastReportedTick = packet.tick;
    client.viewX = packet.viewX;
    client.viewY = packet.viewY;
    setPartnerCamera(packet.viewX, packet.viewY);

    // The pong carries the client's rng at the tick it answered on. The host passed that
    // tick moments ago and still remembers its own rng there, so every pong is a desync
    // check - not only the rare one that lands on exactly the tick of a ping.
    //
    // A later match does NOT mean the client is back in sync. The rng is one fixed sequence
    // and a desync only shifts the position in it; once the two worlds draw a different
    // number of values in some tick, the positions can line up again while the worlds stay
    // different (seen in the self test six ticks after a deliberate desync). Only a resync
    // clears the flag (onReceiveStateRequestPacket).
    if (packet.tick < client.ignorePongsBeforeTick)
    {
        return;
    }
    if (const auto local = DesyncGuard::lookup(packet.tick))
    {
        const bool match = local->srand0 == packet.srand0 && local->srand1 == packet.srand1;
        if (!match && !client.desyncReported)
        {
            client.desyncReported = true;
            Logging::error("NET-DESYNC server: client #{} '{}' rng mismatch at tick {}: host={:#x}/{:#x} client={:#x}/{:#x}",
                client.id, client.name, packet.tick, local->srand0, local->srand1, packet.srand0, packet.srand1);
            DesyncGuard::requestSnapshotAsHost(fmt::format("rng mismatch with client #{} at tick {}", client.id, packet.tick));
        }
    }

    // The world checksum catches what the rng has not noticed yet (see DesyncGuard.h).
    if (packet.sumTick != 0 && packet.sumTick >= client.ignorePongsBeforeTick && !client.desyncReported)
    {
        if (const auto local = DesyncGuard::lookupWorldSum(packet.sumTick))
        {
            const DesyncGuard::WorldSum remote{ packet.sumElements, packet.sumMoney, packet.sumVehicles };
            if (!(*local == remote))
            {
                client.desyncReported = true;
                Logging::error("NET-WORLDSUM: client #{} '{}' world differs at tick {}: host els={} money={} vehicles={}, client els={} money={} vehicles={}",
                    client.id, client.name, packet.sumTick, local->elements, local->money, local->vehicles,
                    remote.elements, remote.money, remote.vehicles);
                DesyncGuard::requestSnapshotAsHost(fmt::format("world checksum mismatch with client #{} at tick {}", client.id, packet.sumTick));
            }
        }
    }
}

uint32_t NetworkServer::getWorstRttMs() const
{
    uint32_t worst = 0;
    for (auto& client : _clients)
    {
        worst = std::max(worst, client->rttMs);
    }
    return worst;
}

uint32_t NetworkServer::getLeadTicks() const
{
    const auto serverTick = getGameState().scenarioTicks;

    uint32_t lead = 0;
    for (auto& client : _clients)
    {
        // A client that has not reported a tick yet is still receiving the map, so it
        // must not hold the host back.
        if (client->lastReportedTick == 0)
        {
            continue;
        }

        const auto behind = static_cast<int32_t>(serverTick - client->lastReportedTick);
        if (behind > 0)
        {
            lead = std::max(lead, static_cast<uint32_t>(behind));
        }
    }
    return lead;
}

void NetworkServer::logDiagnostics()
{
    const auto now = Platform::getTime();
    if (_clients.empty())
    {
        return;
    }

    // Same cadence as the client: every 10 s normally, every second while a client lags,
    // has a high ping, commands are queued or a desync is open.
    const auto serverTick = getGameState().scenarioTicks;
    bool anomaly = !_gameCommands.empty();
    for (auto& client : _clients)
    {
        anomaly |= client->rttMs > 300 || client->desyncReported
            || static_cast<int32_t>(serverTick - client->lastReportedTick) > 60;
    }
    if (now - _lastDiagLogTime < (anomaly ? 1000u : 10000u))
    {
        return;
    }
    _lastDiagLogTime = now;
    for (auto& client : _clients)
    {
        Logging::info("NET-DIAG server: client #{} '{}' rtt={}ms clientTick={} serverTick={} tickLag={} queuedCmds={}",
            static_cast<int>(client->id), client->name, client->rttMs, client->lastReportedTick, serverTick,
            static_cast<int32_t>(serverTick - client->lastReportedTick), static_cast<uint32_t>(_gameCommands.size()));
    }
}

void NetworkServer::updateClients()
{
    for (auto& client : _clients)
    {
        client->connection->update();
    }
}

void NetworkServer::sendChatMessage(std::string_view message)
{
    std::unique_lock<std::mutex> lk(_chatMessageQueueSync);
    _chatMessageQueue.push({ 0, std::string(message) });
}

void NetworkServer::sendGameCommand(uint32_t index, uint32_t tick, CompanyId company, const OpenLoco::GameCommands::registers& regs, uint32_t result, client_id_t sender)
{
    GameCommandPacket packet;
    packet.sender = sender;
    packet.index = index;
    packet.tick = tick;
    packet.company = company;
    packet.regs = regs;
    packet.result = result;
    sendPacketToAll(packet);
}

void NetworkServer::queueGameCommand(CompanyId company, const OpenLoco::GameCommands::registers& regs, client_id_t origin)
{
    GameCommandPacket newPacket;
    newPacket.index = ++_gameCommandIndex;
    newPacket.tick = 0;
    newPacket.company = company;
    newPacket.regs = regs;
    _gameCommands.push(newPacket);
    _gameCommandOrigins.push(origin);
}

std::string NetworkServer::describeOrigin(client_id_t origin) const
{
    if (origin == 0)
    {
        return "host";
    }
    for (const auto& client : _clients)
    {
        if (client->id == origin)
        {
            return fmt::format("client#{}('{}')", origin, client->name);
        }
    }
    return fmt::format("client#{}", origin);
}

void NetworkServer::runGameCommands(uint32_t completedTick)
{
    // Stamped with the last finished tick whether this runs inside a tick or from the pause
    // and lead-brake pumps outside one; see the call in tickLogic() for why that matters.
    const auto tick = completedTick;

    // Execute all following commands if previously received
    while (!_gameCommands.empty())
    {
        auto& gc = _gameCommands.front();

        // A replicated command must never see this machine's own construction previews. The
        // ghost elements are local only - they are placed every frame while a player hovers the
        // build tool and are never sent over the network. But they sit in the tile like real
        // elements: getStationElement() happily returns a ghost station, so the placing player's
        // instance takes the "replace the existing station" branch while every other instance
        // takes "create a new one". Same command, same tick, two different worlds - and the
        // station ends up missing on exactly the machine that placed it.
        Ui::Windows::Construction::removeConstructionGhosts();
        VehicleManager::removeGhostPlacements();
        // ...and a belt-and-braces sweep for previews whose bookkeeping was lost, which
        // would otherwise sit in the tile and quietly change what this command costs.
        World::TileManager::removeAllGhostElements();

        // The balance the command is about to see. A cost that matches on both machines
        // while the balances behind it do not is the difference between a command that
        // went wrong and a world that had already drifted before the command arrived.
        const auto describeMoney = [](CompanyId id) {
            const auto* company = CompanyManager::get(id);
            if (company == nullptr)
            {
                return std::string("?/?");
            }
            return std::to_string(company->cash.asInt64()) + "/" + std::to_string(static_cast<int32_t>(company->currentLoan));
        };
        const auto moneyBefore = describeMoney(gc.company);

        const auto orderTableBefore = Vehicles::OrderManager::orderTableLength();
        // Same reason as on the client: company 0 is shared, so a failing client command
        // would pop up an error box here with a stale title. Only the host's own commands
        // (origin 0) may show one, and with a neutral title.
        const client_id_t origin = _gameCommandOrigins.empty() ? client_id_t{ 0 } : _gameCommandOrigins.front();
        auto execRegs = gc.regs;
        if (origin != 0)
        {
            execRegs.bx |= GameCommands::Flags::noErrorWindow;
        }
        else
        {
            GameCommands::setErrorTitle(StringIds::cannot_carry_out_action);
        }
        auto result = GameCommands::doCommandForReal(static_cast<GameCommands::GameCommand>(gc.regs.esi), gc.company, execRegs);
        // Up/down/reverse move orders of different sizes around without changing the table
        // length - the cached label offsets go stale all the same (client crash after
        // vehicleOrderUp, 20.11.2026).
        const auto executedCommand = static_cast<GameCommands::GameCommand>(gc.regs.esi);
        const bool ordersReshuffled = executedCommand == GameCommands::GameCommand::vehicleOrderUp
            || executedCommand == GameCommands::GameCommand::vehicleOrderDown
            || executedCommand == GameCommands::GameCommand::vehicleOrderReverse;
        if (ordersReshuffled || Vehicles::OrderManager::orderTableLength() != orderTableBefore)
        {
            // The vehicle order windows build their map labels from raw offsets into the global
            // order table. In a network game the ui built them before this command was
            // acknowledged, so they describe the table as it looked one command ago; now that
            // the table has shifted they point into the middle of other orders, and the
            // drawing code reads a garbage order type from them. Throw them away.
            Vehicles::OrderManager::clearNumDisplayFrames();
        }

        // The result matters as much as the fact that the command ran. Both sides execute
        // the identical command, but if it succeeds here and fails there - not enough money,
        // a tile that differs, a precondition that only holds on one side - the two worlds
        // part ways without a single packet being lost.
        // The tile element count is a blunt but effective canary: two worlds that hold a
        // different number of elements have already parted ways, whatever the costs say.
        if (!_gameCommandOrigins.empty())
        {
            _gameCommandOrigins.pop();
        }
        Logging::info("CMD-EXEC server: idx={} cmd={} tick={} company={} result={} money={}->{} els={} name={} by={}",
            gc.index, gc.regs.esi, tick, static_cast<int>(gc.company),
            result == GameCommands::kFailure
                ? "FAILED(err=" + std::to_string(GameCommands::getErrorText()) + ")"
                : std::to_string(static_cast<int32_t>(result)),
            moneyBefore, describeMoney(gc.company),
            World::TileManager::countUsedElements(),
            GameCommands::getCommandName(gc.regs.esi),
            describeOrigin(origin));


        _executedGameCommandIndex = gc.index;

        // TODO We can't do this, we have to send a dummy command to the clients
        //      otherwise we skip a game command index
        // if (result != 0x80000000)
        // {
        sendGameCommand(gc.index, tick, gc.company, gc.regs, result, origin);
        // }

        _gameCommands.pop();
    }
}
