#include "NetworkClient.h"
#include "Config.h"
#include "DesyncGuard.h"
#include "GameCommands/GameCommands.h"
#include "GameState.h"
#include "Localisation/StringIds.h"
#include "Logging.h"
#include "Map/TileManager.h"
#include "Objects/ObjectIndex.h"
#include "NetworkConnection.h"
#include "S5/S5.h"
#include "SceneManager.h"
#include "Ui/WindowManager.h"
#include "Vehicles/OrderManager.h"
#include "Vehicles/VehicleManager.h"
#include "World/CompanyManager.h"
#include <OpenLoco/Core/BinaryStream.h>
#include <OpenLoco/Platform/Platform.h>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace OpenLoco;
using namespace OpenLoco::Network;
using namespace OpenLoco::Diagnostics;

NetworkClient::~NetworkClient()
{
    close();
}

NetworkClientStatus NetworkClient::getStatus() const
{
    return _status;
}

uint32_t NetworkClient::getLocalTick() const
{
    return _localTick;
}

void NetworkClient::connect(std::string_view host, port_t port)
{
    auto szHost = std::string(host);
    _serverEndpoint = Socket::resolve(Protocol::any, szHost, port);

    _sockets.push_back(Socket::createUdp());
    auto& socket = _sockets.back();
    _serverConnection = std::make_unique<NetworkConnection>(socket.get(), _serverEndpoint->clone());

    try {
        Logging::info("Step 1: beginReceivePacketLoop");
        beginReceivePacketLoop();
        Logging::info("Step 2: status=connecting");
        _status = NetworkClientStatus::connecting;
        _timeout = Platform::getTime() + 5000;
        Logging::info("Step 3: sendConnectPacket");
        sendConnectPacket();
        Logging::info("Step 4: initStatus");
        initStatus("Connecting to " + szHost + "...");
        Logging::info("Step 5: connect() done");
    } catch (const std::exception& e) {
        Logging::error("JOIN-DEBUG: connect() threw: type={} what()={}", typeid(e).name(), e.what());
        throw;
    } catch (...) {
        Logging::error("JOIN-DEBUG: connect() threw unknown");
        throw;
    }
}

void NetworkClient::onClose()
{
    _serverConnection = nullptr;
    if (_status != NetworkClientStatus::none && _status != NetworkClientStatus::connecting)
    {
        _status = NetworkClientStatus::closed;
        SceneManager::removeSceneFlags(SceneManager::Flags::networked);
        Logging::info("Disconnected from server");
    }
    else if (_status == NetworkClientStatus::connecting)
    {
        endStatus("Failed to connect to server");
        _status = NetworkClientStatus::closed;
    }
}

void NetworkClient::onUpdate()
{
    processReceivedPackets();
    if (_status == NetworkClientStatus::connecting)
    {
        if (Platform::getTime() >= _timeout)
        {
            close();
            Logging::info("Failed to connect to server");
            endStatus("Failed to connect to server");
        }
    }
    else
    {
        if (_resyncPending && Platform::getTime() >= _resyncTimeout)
        {
            // Give the world back to the player rather than leaving it frozen. They are
            // still out of sync, but they can see that, and try again.
            _resyncPending = false;
            _desynced = true;
            Logging::error("CLIENT-STATE: resync timed out, {} of {} chunks arrived",
                _requestStateReceivedChunks, _requestStateNumChunks);
            endStatus("Resynchronising failed - the state did not arrive");
        }

        if (hasTimedOut())
        {
            Logging::info("Connection with server timed out");
            close();
        }
        else
        {
            switch (_status)
            {
                case NetworkClientStatus::connectedSuccessfully:
                    sendRequestStatePacket();
                    _status = NetworkClientStatus::waitingForState;
                    break;
                case NetworkClientStatus::waitingForState:
                    break;
                default:
                    break;
            }
        }
    }
}

void NetworkClient::processReceivedPackets()
{
    if (_serverConnection != nullptr)
    {
        while (auto packet = _serverConnection->takeNextPacket())
        {
            // Counted instead of logged. This is the hottest path in the client: every
            // ping and every game command passes through here, and writing a line to both
            // the console and the log file for each one costs real time - console I/O on
            // Windows is synchronous and can block. The count goes out once per second
            // with the rest of the diagnostics instead.
            _packetsSinceDiag++;
            onReceivePacketFromServer(*packet);

            // A packet handler may close the connection
            if (_serverConnection == nullptr)
            {
                return;
            }
        }
        _serverConnection->update();
    }
}

bool NetworkClient::hasTimedOut() const
{
    if (_serverConnection != nullptr)
    {
        return _serverConnection->hasTimedOut();
    }
    return false;
}

void NetworkClient::onReceivePacket([[maybe_unused]] IUdpSocket& socket, std::unique_ptr<INetworkEndpoint> endpoint, const Packet& packet)
{
    // TODO do we really need the check, it is possible but unlikely
    //      for something else to hijack the UDP client port
    if (_serverEndpoint != nullptr && endpoint->equals(*_serverEndpoint))
    {
        _serverConnection->receivePacket(packet);
    }
}

void NetworkClient::onCancel()
{
    switch (_status)
    {
        case NetworkClientStatus::connecting:
            Logging::info("Connecting to server cancelled");
            close();
            break;
        default:
            break;
    }
}

void NetworkClient::onReceivePacketFromServer(const Packet& packet)
{
    switch (packet.header.kind)
    {
        case PacketKind::connectResponse:
            receiveConnectionResponsePacket(*reinterpret_cast<const ConnectResponsePacket*>(packet.data));
            break;
        case PacketKind::requestStateResponse:
            receiveRequestStateResponsePacket(*reinterpret_cast<const RequestStateResponse*>(packet.data));
            break;
        case PacketKind::requestStateResponseChunk:
            receiveRequestStateResponseChunkPacket(*reinterpret_cast<const RequestStateResponseChunk*>(packet.data));
            break;
        case PacketKind::modList:
            if (packet.header.dataSize >= offsetof(ModListPacket, headers))
            {
                receiveModListPacket(*reinterpret_cast<const ModListPacket*>(packet.data));
            }
            break;
        case PacketKind::receiveChatMessage:
            receiveChatMessagePacket(*reinterpret_cast<const ReceiveChatMessage*>(packet.data));
            break;
        case PacketKind::ping:
            receivePingPacket(*reinterpret_cast<const PingPacket*>(packet.data));
            break;
        case PacketKind::gameCommand:
            receiveGameCommandPacket(*reinterpret_cast<const GameCommandPacket*>(packet.data));
            break;
        default:
            break;
    }
}

void NetworkClient::sendConnectPacket()
{
    // The player's name for the host's log (who did what, who joined). The preferred owner
    // name from the options if one is set - nobody had, so every log said '            ' -
    // otherwise the Windows user name. Always zero terminated: strncpy does not do that
    // when the name fills the field.
    const auto& config = Config::get();
    std::string name = config.preferredOwnerName;
    if (name.find_first_not_of(' ') == std::string::npos)
    {
        const char* user = std::getenv("USERNAME");
        name = user != nullptr ? user : "Player";
    }
    ConnectPacket packet;
    std::strncpy(packet.name, name.c_str(), sizeof(packet.name) - 1);
    packet.name[sizeof(packet.name) - 1] = '\0';
    packet.version = kNetworkVersion;
    Logging::info("NET-NAME: joining as '{}'", packet.name);
    _serverConnection->sendPacket(packet);
}

void NetworkClient::requestResync()
{
    if (_status != NetworkClientStatus::connected)
    {
        return;
    }

    Logging::info("CLIENT-STATE: resync requested at tick {}", _localTick);

    // Keep queueing what arrives from here on, but stop acting on it. Commands applied to
    // the world we are about to discard would be lost from the one that replaces it, and
    // the server will not send them a second time. processFullState sorts the queue out
    // once it knows which index the fresh state was taken at.
    _resyncPending = true;
    // State chunks travel over udp with no retransmission, so a lost one would otherwise
    // leave the game frozen for good waiting for a chunk that is never coming.
    _resyncTimeout = Platform::getTime() + 30000;
    _requestStateReceivedBytes = 0;
    _requestStateNumChunks = 0;
    _requestStateReceivedChunks = 0;

    initStatus("Resynchronising with server...");
    sendRequestStatePacket();
}

void NetworkClient::sendRequestStatePacket()
{
    _requestStateCookie = (std::rand() << 16) | std::rand();
    _requestStateChunksReceived.clear();

    RequestStatePacket packet;
    packet.cookie = _requestStateCookie;
    packet.phase = 0;
    _requestStateStartTime = Platform::getTime();
    _serverConnection->sendPacket(packet);
}

void NetworkClient::receiveModListPacket(const ModListPacket& list)
{
    if (list.cookie != _requestStateCookie || _serverConnection == nullptr)
    {
        return;
    }

    // Tell the host which of its mods are not installed here; only those come with the world.
    // A mod "installed" here but broken (not in the object index) counts as missing, so the
    // host's copy gets a chance to replace it.
    RequestStatePacket answer;
    answer.cookie = list.cookie;
    answer.phase = 1;
    answer.count = std::min<uint16_t>(list.count, kMaxModListEntries);
    size_t missing = 0;
    for (uint16_t i = 0; i < answer.count; i++)
    {
        if (!ObjectManager::isObjectInstalled(list.headers[i]))
        {
            answer.missing[i / 8] |= static_cast<uint8_t>(1U << (i % 8));
            missing++;
            Logging::info("NET-MODS: missing here: {} ({:08X})", list.headers[i].getName(), list.headers[i].checksum);
        }
    }
    Logging::info("NET-MODS: host world uses {} mod(s), {} missing here", answer.count, missing);
    _serverConnection->sendPacket(answer);
}

void NetworkClient::receiveConnectionResponsePacket(const ConnectResponsePacket& response)
{
    if (response.result == ConnectionResult::success)
    {
        _status = NetworkClientStatus::connectedSuccessfully;
        setStatus("Connected to server successfully");
        // NOTE: do NOT set the 'networked' scene flag here. At this point we are still on
        // the title screen and the game world has not been loaded yet, so the networked
        // tick path would run over uninitialised state (nullptr vehicles) and trigger an
        // access violation (0xc0000005). The flag is set at the end of processFullState
        // instead, once importSaveToGameState has built the world.
    }
    else
    {
        // Copy into a guaranteed null terminated buffer before touching it as a string:
        // the packet came off the wire and we cannot trust it to be terminated.
        char message[sizeof(response.message) + 1]{};
        std::memcpy(message, response.message, sizeof(response.message));

        close();
        Logging::error("Server refused the connection: {}", message);
        endStatus(message[0] != '\0' ? message : "Server refused the connection");
    }
}

void NetworkClient::receiveRequestStateResponsePacket(const RequestStateResponse& response)
{
    if (response.cookie == _requestStateCookie)
    {
        _requestStateNumChunks = response.numChunks;
        _requestStateTotalSize = response.totalSize;
        _requestStateReceivedChunks = 0;
    }
}

void NetworkClient::receiveRequestStateResponseChunkPacket(const RequestStateResponseChunk& responseChunk)
{
    if (responseChunk.cookie == _requestStateCookie)
    {
        if (_requestStateChunksReceived.size() <= responseChunk.index)
        {
            _requestStateChunksReceived.resize(responseChunk.index + 1);
        }

        auto& rchunk = _requestStateChunksReceived[responseChunk.index];
        if (rchunk.data.size() == 0)
        {
            rchunk.offset = responseChunk.offset;
            rchunk.data.assign(responseChunk.data, responseChunk.data + responseChunk.dataSize);
            _requestStateReceivedChunks++;

            _requestStateReceivedBytes += responseChunk.dataSize;
            setStatus("Receiving state: " + std::to_string(_requestStateReceivedBytes) + " / " + std::to_string(_requestStateTotalSize));
        }

        if (_requestStateReceivedChunks >= _requestStateNumChunks)
        {
            // Construct full data
            std::vector<uint8_t> fullData;
            for (size_t i = 0; i < _requestStateChunksReceived.size(); i++)
            {
                fullData.insert(fullData.end(), _requestStateChunksReceived[i].data.begin(), _requestStateChunksReceived[i].data.end());
            }

            clearStatus();
            _status = NetworkClientStatus::connected;

            Logging::info("NET-XFER: world arrived, {} chunk(s), {} bytes in {} ms",
                _requestStateNumChunks, _requestStateTotalSize, Platform::getTime() - _requestStateStartTime);
            processFullState(fullData);
        }
    }
}

void NetworkClient::processFullState(std::span<uint8_t const> fullData)
{
    auto* extra = reinterpret_cast<const ExtraState*>(fullData.data() + fullData.size() - sizeof(ExtraState));
    _localGameCommandIndex = extra->gameCommandIndex;
    _localTick = extra->tick;
    updateLocalTick();

    // Everything up to and including the index the snapshot was taken at is already baked
    // into the state we are about to load. Left in the queue those packets would never match
    // _localGameCommandIndex + 1 again and would block every command behind them for good.
    _receivedGameCommands.remove_if([this](const GameCommandPacket& packet) {
        return packet.index <= _localGameCommandIndex;
    });
    _resyncPending = false;
    _desynced = false;
    _logImportedState = true;
    // The rng history and any waiting server samples describe the world being replaced.
    _pendingRngSamples.clear();
    DesyncGuard::reset();

    BinaryStream bs(fullData.data(), fullData.size() - sizeof(ExtraState));

    // Enter networked mode BEFORE the import, not after. importSaveToGameState() ends by
    // throwing GameException::Interrupt to abandon the current tick once the new state is
    // in place (S5.cpp, "Tick interrupted"), so anything written after that call is simply
    // never reached. Setting the flag afterwards left the client permanently believing it
    // was in a single player game: it kept its own game speed, showed the fast forward
    // buttons the host correctly hides, skipped the networked catch-up path, and froze on
    // pause because the pause branch is meant to apply to the host alone.
    //
    // Here is in fact the safest point for it. The original crash this flag placement was
    // meant to avoid came from setting it on the title screen, where the tick code then ran
    // over a world that did not exist yet. That same Interrupt exception guarantees no tick
    // can run between this line and the world being fully loaded.
    SceneManager::addSceneFlags(SceneManager::Flags::networked);
    Logging::info("CLIENT-STATE: entering networked mode, importing full state (tick={})", _localTick);

    S5::importSaveToGameState(bs, S5::LoadFlags::none);
}

void NetworkClient::receiveChatMessagePacket(const ReceiveChatMessage& packet)
{
    Network::receiveChatMessage(packet.sender, packet.getText());
}

void NetworkClient::receivePingPacket(const PingPacket& packet)
{
    if (_status != NetworkClientStatus::connected)
    {
        return;
    }

    const auto now = Platform::getTime();
    _lastPingTime = now;
    _rttMs = packet.rttMs;
    setPartnerCamera(packet.viewX, packet.viewY);

    // Answer immediately so the server can measure the round trip time.
    sendPongPacket(packet);

    // Update the latest knowledge of server state
    _serverTick = std::max(_serverTick, packet.tick);
    _serverGameCommandIndex = std::max(_serverGameCommandIndex, packet.gameCommandIndex);

    if (_localGameCommandIndex == _serverGameCommandIndex)
    {
        // No pending game commands, we can update to this tick
        _localTick = packet.tick;
    }

    // Desync detection. This used to compare only when the client stood on exactly the tick
    // the server reported - which a client running a few ticks behind almost never does, so
    // a desync went unnoticed for a minute and more. Now the server's sample is checked
    // against this instance's rng history: right away if we are past that tick, otherwise
    // as soon as we reach it (onTickEnd).
    auto& gameState = getGameState();
    if (!_desynced)
    {
        const ServerRngSample sample{ packet.tick, packet.srand0, packet.srand1 };
        if (gameState.scenarioTicks >= packet.tick)
        {
            checkServerRngSample(sample);
        }
        else
        {
            _pendingRngSamples.push_back(sample);
            if (_pendingRngSamples.size() > 16)
            {
                _pendingRngSamples.erase(_pendingRngSamples.begin());
            }
        }
    }

    // Periodic connection report, once per second.
    // Every 10 s while all is well, every second while something looks off: a line per
    // second made up most of every log and buried the few lines that mattered.
    const bool diagAnomaly = getTickLag() > 60 || _serverGameCommandIndex != _localGameCommandIndex
        || _rttMs > 300 || _desynced;
    if (now - _lastDiagLogTime >= (diagAnomaly ? 1000u : 10000u))
    {
        _lastDiagLogTime = now;

        // Report the head of the command queue too. If the client ever stops advancing
        // while commands pile up, this says immediately whether it is waiting for a tick
        // or whether the command it needs next never arrived: wantIdx != nextIdx means a
        // packet was lost and the queue can never drain on its own.
        uint32_t nextIdx = 0;
        uint32_t nextTick = 0;
        if (!_receivedGameCommands.empty())
        {
            nextIdx = _receivedGameCommands.front().index;
            nextTick = _receivedGameCommands.front().tick;
        }

        Logging::info("NET-DIAG client: rtt={}ms tickLag={} localTick={} serverTick={} scenarioTick={} gcLag={} nextIdx={}@{} wantIdx={} pkts/s={} desynced={}",
            _rttMs, getTickLag(), _localTick, _serverTick, gameState.scenarioTicks,
            static_cast<int32_t>(_serverGameCommandIndex - _localGameCommandIndex),
            nextIdx, nextTick, _localGameCommandIndex + 1, _packetsSinceDiag, _desynced ? 1 : 0);

        _packetsSinceDiag = 0;
    }
}

void NetworkClient::checkServerRngSample(const ServerRngSample& sample)
{
    const auto local = DesyncGuard::lookup(sample.tick);
    if (!local || _desynced)
    {
        return;
    }
    if (local->srand0 != sample.srand0 || local->srand1 != sample.srand1)
    {
        _desynced = true;
        Logging::error("NET-DESYNC: rng mismatch at tick {}: local={:#x}/{:#x} server={:#x}/{:#x} (checked at local tick {})",
            sample.tick, local->srand0, local->srand1, sample.srand0, sample.srand1, getGameState().scenarioTicks);
        DesyncGuard::onDesyncDetectedAsClient(sample.tick);
    }
}

void NetworkClient::onTickEnd(uint32_t tick)
{
    for (auto it = _pendingRngSamples.begin(); it != _pendingRngSamples.end();)
    {
        if (it->tick <= tick)
        {
            checkServerRngSample(*it);
            it = _pendingRngSamples.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void NetworkClient::sendPongPacket(const PingPacket& ping)
{
    if (_serverConnection == nullptr)
    {
        return;
    }
    // While a resync is under way this world is about to be thrown away. Its tick and rng
    // would only make the host report the same desync a second time (seen in the self
    // test). The state chunks being acknowledged keep the connection alive meanwhile.
    if (_resyncPending)
    {
        return;
    }

    auto& gameState = getGameState();

    PongPacket packet;
    packet.timestamp = ping.timestamp;
    packet.tick = gameState.scenarioTicks;
    packet.srand0 = gameState.rng.srand_0();
    packet.srand1 = gameState.rng.srand_1();
    // End-of-tick rng, as the host's history holds it; commands run after the tick (stamped
    // with it) have already moved the live value.
    if (const auto atTickEnd = DesyncGuard::lookup(packet.tick))
    {
        packet.srand0 = atTickEnd->srand0;
        packet.srand1 = atTickEnd->srand1;
    }
    getLocalCamera(packet.viewX, packet.viewY);
    if (const auto sum = DesyncGuard::latestWorldSum())
    {
        packet.sumTick = sum->first;
        packet.sumElements = sum->second.elements;
        packet.sumMoney = sum->second.money;
        packet.sumVehicles = sum->second.vehicles;
    }
    _serverConnection->sendPacket(packet);
}

uint32_t NetworkClient::getRttMs() const
{
    return _rttMs;
}

int32_t NetworkClient::getTickLag() const
{
    return static_cast<int32_t>(_serverTick - getGameState().scenarioTicks);
}

uint32_t NetworkClient::getMsSinceLastPing() const
{
    if (_lastPingTime == 0)
    {
        return 0;
    }
    return Platform::getTime() - _lastPingTime;
}

bool NetworkClient::isDesynced() const
{
    return _desynced;
}

void NetworkClient::receiveGameCommandPacket(const GameCommandPacket& packet)
{
    // Update the latest knowledge of server state
    _serverTick = std::max(_serverTick, packet.tick);
    _serverGameCommandIndex = std::max(_serverGameCommandIndex, packet.index);

    // Catch old or repeated game command index
    assert(packet.index > _localGameCommandIndex);

    // Insert into ordered game command queue
    bool inserted = false;
    for (auto it = _receivedGameCommands.begin(); it != _receivedGameCommands.end(); it++)
    {
        auto& p = *it;

        // Catch duplicate game command index
        assert(packet.index != p.index);

        if (packet.index <= p.index)
        {
            _receivedGameCommands.insert(it, packet);
            inserted = true;
            break;
        }
    }

    if (!inserted)
    {
        _receivedGameCommands.push_back(packet);
    }

    // This used to return early on an out of order insert and skip updateLocalTick().
    // Packets travel over UDP and do arrive out of order, and the packet that lands in
    // the middle is frequently the missing one at the front of the queue - exactly the
    // one whose tick we need in order to be allowed to keep ticking. Skipping the update
    // there left the client stuck on its current tick with a growing command backlog.
    updateLocalTick();
}

void NetworkClient::sendChatMessage(std::string_view message)
{
    if (_serverConnection != nullptr)
    {
        SendChatMessage packet;
        packet.length = static_cast<uint16_t>(message.size() + 1);
        std::memcpy(packet.text, message.data(), message.size());
        _serverConnection->sendPacket(packet);
    }
}

void NetworkClient::sendGameCommand(CompanyId company, const OpenLoco::GameCommands::registers& regs)
{
    if (_serverConnection != nullptr && _status == NetworkClientStatus::connected)
    {
        GameCommandPacket packet;
        packet.company = company;
        packet.regs = regs;
        _serverConnection->sendPacket(packet);
    }
}

void NetworkClient::updateLocalTick()
{
    // If we have the next game command, we can set local tick to the tick for that command
    if (!_receivedGameCommands.empty())
    {
        auto& nextGameCommand = _receivedGameCommands.front();
        if (nextGameCommand.index == _localGameCommandIndex + 1)
        {
            // We already have the next game command, so we can update to the tick for that command
            _localTick = nextGameCommand.tick;
        }
    }
}

bool NetworkClient::shouldProcessTick(uint32_t tick) const
{
    if (_status != NetworkClientStatus::connected)
    {
        return true;
    }

    return _localTick >= tick;
}

void NetworkClient::runGameCommandsForTick(uint32_t tick)
{
    if (_status != NetworkClientStatus::connected || _resyncPending)
    {
        return;
    }

    if (_logImportedState)
    {
        // Counterpart of the host's RESYNC-EXPORT. Same tick and different els or money means
        // the transfer itself was not faithful; same figures means the worlds parted later.
        _logImportedState = false;
        Logging::info("RESYNC-IMPORTED: tick={} idx={} els={} money={}",
            getGameState().scenarioTicks, _localGameCommandIndex, World::TileManager::countRealElements(),
            CompanyManager::get(CompanyId(0))->cash.asInt64());
    }

    // Execute all following commands if previously received
    while (!_receivedGameCommands.empty())
    {
        auto& nextPacket = _receivedGameCommands.front();
        if (nextPacket.index == _localGameCommandIndex + 1 && nextPacket.tick == tick)
        {
            _localGameCommandIndex++;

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
            const auto moneyBefore = describeMoney(nextPacket.company);

            const auto orderTableBefore = Vehicles::OrderManager::orderTableLength();
            // Both players run company 0, so a failing command of the host would open an error
            // window on this screen too - titled with whatever this player last set, which right
            // after joining is "Can't rename this company". The host already saw the error on his
            // own screen. A client only knows the host as sender 0; with two players everything
            // else is its own command, for which a neutral title replaces the stale one.
            auto execRegs = nextPacket.regs;
            if (nextPacket.sender == 0)
            {
                execRegs.bx |= GameCommands::Flags::noErrorWindow;
            }
            else
            {
                GameCommands::setErrorTitle(StringIds::cannot_carry_out_action);
            }
            const auto result = GameCommands::doCommandForReal(static_cast<GameCommands::GameCommand>(nextPacket.regs.esi), nextPacket.company, execRegs);
            // Up/down/reverse move orders of different sizes around without changing the table
            // length - the cached label offsets go stale all the same (client crash after
            // vehicleOrderUp, 20.11.2026).
            const auto executedCommand = static_cast<GameCommands::GameCommand>(nextPacket.regs.esi);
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

            // On a failure the error string id says WHY, and "why" is the whole question when
            // one machine refuses what the other accepted. 65535 means the command bailed out
            // without setting one at all, which is worth knowing too.
            const auto describeResult = [](uint32_t value) {
                return value == GameCommands::kFailure
                    ? "FAILED(err=" + std::to_string(GameCommands::getErrorText()) + ")"
                    : std::to_string(static_cast<int32_t>(value));
            };

            // The tile element count is a blunt but effective canary: two worlds that hold a
            // different number of elements have already parted ways, whatever the costs say.
            Logging::info("CMD-EXEC client: idx={} cmd={} tick={} company={} result={} money={}->{} els={} name={} by={}",
                nextPacket.index, nextPacket.regs.esi, tick, static_cast<int>(nextPacket.company),
                describeResult(result), moneyBefore, describeMoney(nextPacket.company),
                World::TileManager::countUsedElements(), GameCommands::getCommandName(nextPacket.regs.esi),
                nextPacket.sender == 0 ? std::string("host") : "client#" + std::to_string(nextPacket.sender));


            // The same command on the same tick has to cost the same on both machines. When it
            // does not, the worlds have already parted ways - the rng only notices later, once
            // the difference happens to reach a random draw, and by then the trail is cold.
            // This is the earliest point at which a divergence can be named.
            if (result != nextPacket.result)
            {
                _desynced = true;
                Logging::error("CMD-MISMATCH: idx={} cmd={} tick={} company={} local={} host={}",
                    nextPacket.index, nextPacket.regs.esi, tick, static_cast<int>(nextPacket.company),
                    describeResult(result), describeResult(nextPacket.result));
                DesyncGuard::onDesyncDetectedAsClient(tick);
            }
            _receivedGameCommands.pop_front();
        }
        else
        {
            break;
        }
    }

    updateLocalTick();
}

void NetworkClient::initStatus(std::string_view text)
{
    Ui::Windows::NetworkStatus::open(text, [this]() { onCancel(); });
}

void NetworkClient::setStatus(std::string_view text)
{
    Ui::Windows::NetworkStatus::setText(text);
}

void NetworkClient::endStatus(std::string_view text)
{
    Ui::Windows::NetworkStatus::setText(text, nullptr);
}

void NetworkClient::clearStatus()
{
    Ui::Windows::NetworkStatus::close();
}
