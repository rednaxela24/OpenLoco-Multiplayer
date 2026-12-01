#include "NetworkBase.h"
#include "Logging.h"
#include "Packet.h"
#include <OpenLoco/Platform/Platform.h>
#include <chrono>

using namespace OpenLoco;
using namespace OpenLoco::Network;
using namespace OpenLoco::Diagnostics;

NetworkBase::NetworkBase()
{
}

NetworkBase::~NetworkBase()
{
    close();
}

bool NetworkBase::isClosed() const
{
    return _isClosed;
};

void NetworkBase::receivePacketLoop()
{
    // MEM-DEBUG: Counter to figure out where the memory leak in server mode is coming from.
    // Once a minute we log how often the receive loop ran and how many packets we got - it
    // used to be every 5 seconds, which made up a large part of every log for no finding.
    // Invalid packets are the interesting case and get a warning.
    constexpr int64_t kReportSeconds = 60;
    auto lastReport = std::chrono::steady_clock::now();
    uint64_t loopCount = 0;
    uint64_t packetCount = 0;
    uint64_t validPacketCount = 0;

    while (!_endReceivePacketLoop)
    {
        ++loopCount;
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - lastReport).count() >= kReportSeconds)
        {
            if (packetCount != validPacketCount)
            {
                Logging::warn("MEM-DEBUG: {} of {} packets in the last {}s were invalid",
                    packetCount - validPacketCount, packetCount, kReportSeconds);
            }
            Logging::info("MEM-DEBUG: receivePacketLoop ran {} times in {}s, "
                          "received {} raw packets, {} valid packets",
                loopCount, kReportSeconds, packetCount, validPacketCount);
            loopCount = 0;
            packetCount = 0;
            validPacketCount = 0;
            lastReport = now;
        }

        bool receivedPacket{};
        for (auto& socket : _sockets)
        {
            Packet packet;
            size_t packetSize{};

            std::unique_ptr<INetworkEndpoint> endpoint;
            auto result = socket->receiveData(&packet, sizeof(Packet), &packetSize, &endpoint);
            if (result == NetworkReadPacket::success)
            {
                ++packetCount;
                // Validate packet. packetSize is unsigned: for a datagram shorter than the header,
                // "packetSize - sizeof(PacketHeader)" wrapped around to a huge number and let any
                // dataSize through - up to 65535 bytes read from a 4 KB buffer. Harmless on
                // localhost, not on the open internet (anyone can send to UDP 11754). The bug is
                // in the original OpenLoco code as well.
                if (packetSize >= sizeof(PacketHeader)
                    && packet.header.dataSize <= packetSize - sizeof(PacketHeader)
                    && packet.header.dataSize <= kMaxPacketDataSize)
                {
                    ++validPacketCount;
                    onReceivePacket(*socket, std::move(endpoint), packet);
                }
                receivedPacket = true;
            }
        }
        if (!receivedPacket)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

void NetworkBase::beginReceivePacketLoop()
{
    _endReceivePacketLoop = false;
    _receivePacketThread = std::thread([this] { receivePacketLoop(); });
}

void NetworkBase::endReceivePacketLoop()
{
    _endReceivePacketLoop = true;
    if (_receivePacketThread.joinable())
    {
        _receivePacketThread.join();
    }
    _receivePacketThread = {};
}

void NetworkBase::update()
{
    onUpdate();
}

void NetworkBase::onClose()
{
}

void NetworkBase::onUpdate()
{
}

void NetworkBase::onReceivePacket(IUdpSocket&, std::unique_ptr<INetworkEndpoint>, const Packet&)
{
}

void NetworkBase::close()
{
    if (_isClosed)
    {
        return;
    }

    endReceivePacketLoop();

    onClose();

    _sockets.clear();
    _isClosed = true;
}
