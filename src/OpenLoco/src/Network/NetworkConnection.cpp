#include "NetworkConnection.h"
#include "Logging.h"
#include <OpenLoco/Platform/Platform.h>
#include <cstdlib>
#include <cstring>

using namespace OpenLoco::Network;

constexpr uint32_t kRedeliverTimeout = 1000;
constexpr uint32_t kConnectionTimeout = 15000;

// At most this many packets go out without an ack. The state transfer used to put all of its
// chunks (347 x 4 KB for a resync, far more with mods) on the wire in one burst. Windows gives
// a UDP socket 64 KB of receive buffer by default - about 16 chunks - so the rest was dropped
// on arrival and only came again after kRedeliverTimeout, again all at once. Fourth internet
// game: a resync of 347 chunks took 17 s at 25 ms ping, about 20 chunks a second, and a join
// with mods over two minutes. 32 x 4 KB stays well inside even the default buffer.
constexpr size_t kMaxPacketsInFlight = 32;

NetworkConnection::NetworkConnection(IUdpSocket* socket, std::unique_ptr<INetworkEndpoint> endpoint)
    : _socket(socket)
    , _endpoint(std::move(endpoint))
{
    // Test hook: start the packet numbering just below the 16 bit wrap, so that the self test
    // (selbsttest.ps1 sets it) runs across the wrap within seconds instead of after about 55
    // minutes of play. That wrap is where the duplicate window once ate 50 s of packets.
    if (const char* start = std::getenv("OPENLOCO_NET_SEQ_START"))
    {
        _sendSequence = static_cast<uint16_t>(std::strtoul(start, nullptr, 10));
        OpenLoco::Diagnostics::Logging::info("NET-DUP: packet numbering starts at {} (OPENLOCO_NET_SEQ_START)", _sendSequence);
    }
}

const INetworkEndpoint& NetworkConnection::getEndpoint() const
{
    return *_endpoint;
}

uint32_t NetworkConnection::getTime()
{
    return Platform::getTime();
}

bool NetworkConnection::hasTimedOut() const
{
    auto durationSinceLastPacket = getTime() - _timeOfLastReceivedPacket;
    if (durationSinceLastPacket > kConnectionTimeout)
    {
        return true;
    }
    return false;
}

void NetworkConnection::update()
{
    resendUndeliveredPackets();

    // A handful of duplicates is normal UDP behaviour (a lost ack makes the other side repeat
    // a packet). Hundreds per minute mean real packets are being thrown away - exactly what
    // the sequence window bug did for 50 seconds at a time.
    const auto now = getTime();
    if (now - _lastDuplicateReport >= 60000)
    {
        _lastDuplicateReport = now;
        const auto dropped = _duplicatesDropped.exchange(0);
        if (dropped > 0)
        {
            OpenLoco::Diagnostics::Logging::info("NET-DUP: {} packet(s) dropped as duplicates in the last minute", dropped);
        }
    }
}

bool NetworkConnection::checkOrRecordReceivedSequence(sequence_t sequence)
{
    for (auto s : _receivedSequences)
    {
        if (s == sequence)
        {
            _duplicatesDropped++;
            return true;
        }
    }

    // Forget the OLDEST entry. This used to be pop_back(), which threw away the entry just
    // added and kept the first 1023 sequences of the connection forever. sequence_t is 16 bit,
    // so after 65536 packets (about 55 minutes of play) the numbers start again at 0 - and
    // every packet numbered 0..1022 was then taken for a duplicate: acknowledged, so the
    // sender never repeated it, and silently dropped. About 50 seconds of pings and game
    // commands vanished; the client froze with commands missing for good (03:05, 20.11.2026,
    // 53 minutes into the session) and only a manual resync brought it back.
    while (_receivedSequences.size() >= 1024)
    {
        _receivedSequences.pop_front();
    }

    _receivedSequences.push_back(sequence);
    return false;
}

void NetworkConnection::receivePacket(const Packet& packet)
{
    _timeOfLastReceivedPacket = Platform::getTime();

    logPacket(packet, false, false);
    if (packet.header.kind == PacketKind::ack)
    {
        receiveAcknowledgePacket(packet.header.sequence);
    }
    else
    {
        // Send ACK back, even if we have already received this packet before
        // the ACK we sent before, may not have been delivered successfully
        sendAcknowledgePacket(packet.header.sequence);

        // Only store the packet, if this is the first time we received it
        if (!checkOrRecordReceivedSequence(packet.header.sequence))
        {
            std::unique_lock<std::mutex> lk(_receivedPacketsSync);
            _receivedPackets.push(packet);
        }
    }
}

void NetworkConnection::sendPacket(PacketKind kind, size_t dataSize, const void* packetData)
{
    assert(dataSize <= kMaxPacketDataSize);

    Packet packet;
    packet.header.kind = kind;
    packet.header.sequence = _sendSequence++;
    packet.header.dataSize = static_cast<uint16_t>(dataSize);
    std::memcpy(packet.data, packetData, packet.header.dataSize);

    sendPacket(packet);
}

void NetworkConnection::sendPacket(const Packet& packet)
{
    if (packet.header.kind != PacketKind::ack)
    {
        std::unique_lock<std::mutex> lk(_sentPacketsSync);
        // Keep the order: once something waits, everything after it waits too.
        if (_sentPackets.size() >= kMaxPacketsInFlight || !_pendingPackets.empty())
        {
            _pendingPackets.push_back(packet);
            return;
        }
        auto timestamp = getTime();
        _sentPackets.push_back({ timestamp, packet });
    }

    size_t packetSize = sizeof(PacketHeader) + packet.header.dataSize;
    _socket->sendData(*_endpoint, &packet, packetSize);
    logPacket(packet, true, false);
}

void NetworkConnection::receiveAcknowledgePacket(sequence_t sequence)
{
    std::unique_lock<std::mutex> lk(_sentPacketsSync);
    for (size_t i = 0; i < _sentPackets.size(); i++)
    {
        if (_sentPackets[i].packet.header.sequence == sequence)
        {
            _sentPackets.erase(_sentPackets.begin() + i);
            break;
        }
    }
    // An ack frees a slot: send the next waiting packet right away rather than at the next
    // update, so a transfer runs at the speed of the round trip, not of the frame rate.
    sendPendingPacketsLocked();
}

void NetworkConnection::sendPendingPacketsLocked()
{
    if (_pendingPackets.size() > _maxPendingSeen + 256)
    {
        _maxPendingSeen = static_cast<uint32_t>(_pendingPackets.size());
        OpenLoco::Diagnostics::Logging::info("NET-PACE: {} packet(s) waiting for the send window", _pendingPackets.size());
    }
    while (!_pendingPackets.empty() && _sentPackets.size() < kMaxPacketsInFlight)
    {
        const auto packet = _pendingPackets.front();
        _pendingPackets.pop_front();
        _sentPackets.push_back({ getTime(), packet });
        size_t packetSize = sizeof(PacketHeader) + packet.header.dataSize;
        _socket->sendData(*_endpoint, &packet, packetSize);
        logPacket(packet, true, false);
    }
    if (_pendingPackets.empty())
    {
        _maxPendingSeen = 0;
    }
}

void NetworkConnection::sendAcknowledgePacket(sequence_t sequence)
{
    Packet packet;
    packet.header.kind = PacketKind::ack;
    packet.header.sequence = sequence;
    packet.header.dataSize = 0;
    sendPacket(packet);
}

void NetworkConnection::resendUndeliveredPackets()
{
    std::unique_lock<std::mutex> lk(_sentPacketsSync);
    sendPendingPacketsLocked();
    auto now = getTime();
    auto timestamp = now - kRedeliverTimeout;

    for (size_t i = 0; i < _sentPackets.size(); i++)
    {
        auto& sentPacket = _sentPackets[i];
        if (sentPacket.timestamp < timestamp)
        {
            size_t packetSize = sizeof(PacketHeader) + sentPacket.packet.header.dataSize;
            _socket->sendData(*_endpoint, &sentPacket.packet, packetSize);
            logPacket(sentPacket.packet, true, true);

            sentPacket.timestamp = now;
        }
    }
}

std::optional<Packet> NetworkConnection::takeNextPacket()
{
    std::unique_lock<std::mutex> lk(_receivedPacketsSync);
    if (!_receivedPackets.empty())
    {
        auto packet = _receivedPackets.front();
        _receivedPackets.pop();
        return packet;
    }
    return std::nullopt;
}

[[maybe_unused]] static const char* getPacketKindString(PacketKind kind)
{
    switch (kind)
    {
        case PacketKind::ack: return "ACK";
        case PacketKind::ping: return "PING";
        case PacketKind::connect: return "CONNECT";
        case PacketKind::connectResponse: return "CONNECT RESPONSE";
        case PacketKind::requestState: return "REQUEST STATE";
        case PacketKind::requestStateResponse: return "REQUEST STATE RESPONSE";
        case PacketKind::requestStateResponseChunk: return "REQUEST STATE RESPONSE CHUNK";
        case PacketKind::sendChatMessage: return "SEND CHAT";
        case PacketKind::receiveChatMessage: return "RECEIVE CHAT";
        case PacketKind::gameCommand: return "GAME COMMAND";
        default: return "UNKNOWN";
    }
}

void NetworkConnection::logPacket([[maybe_unused]] const Packet& packet, [[maybe_unused]] bool sent, [[maybe_unused]] bool resend)
{
#if defined(DEBUG)
#ifdef LOG_PACKETS
    auto szDirection = sent ? "SENT" : "RECV";
    auto seq = static_cast<int32_t>(packet.header.sequence);
    auto bytes = static_cast<int32_t>(packet.header.dataSize);
    if (packet.header.kind == PacketKind::ack || packet.header.kind == PacketKind::ping || resend)
    {
#ifdef LOG_ACK_PACKETS
        Logging::info("[{}] #{:04} | ACK", szDirection, seq);
#endif
    }
    else if (resend)
    {
        Logging::info("[{}] #{:04} | RESEND", szDirection, seq);
    }
    else if (packet.header.kind == PacketKind::gameCommand)
    {
        auto kind = getPacketKindString(packet.header.kind);
        const auto& gc = packet.Cast<GameCommandPacket>();
        Logging::info("[{}] #{:04} | {} (Index = {} Tick = {} Command = {})", szDirection, seq, kind, gc->index, gc->tick, gc->regs.esi);
    }
    else
    {
        auto kind = getPacketKindString(packet.header.kind);
        Logging::info("[{}] #{:04} | {} ({} bytes)", szDirection, seq, kind, bytes);
    }
#endif
#endif
}
