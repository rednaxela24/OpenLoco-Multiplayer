#pragma once

#include "GameCommands/GameCommands.h"
#include "Network.h"
#include "Objects/Object.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace OpenLoco::Network
{
    using sequence_t = uint16_t;

#pragma pack(push, 1)
    enum class PacketKind : uint16_t
    {
        unknown,
        ack,
        ping,
        connect,
        connectResponse,
        requestState,
        requestStateResponse,
        requestStateResponseChunk,
        sendChatMessage,
        receiveChatMessage,
        gameCommand,
        // Answer from a client to a PingPacket, used to measure the round trip time.
        // Appended at the end so that all existing kind values keep their numbers.
        pong,
        // Server -> client before a state transfer: the custom objects (mods) the world uses.
        // The client answers with RequestStatePacket phase 1 saying which of them it lacks.
        modList,
    };

    struct PacketHeader
    {
        PacketKind kind{};
        sequence_t sequence{};
        uint16_t dataSize{};
    };

    constexpr uint16_t kMaxPacketDataSize = kMaxPacketSize - sizeof(PacketHeader);

    struct Packet
    {
        PacketHeader header;
        uint8_t data[kMaxPacketDataSize]{};

        template<typename T>
        const T* cast() const
        {
            return reinterpret_cast<const T*>(data);
        }

        template<PacketKind TKind, typename T>
        const T* as() const
        {
            if (header.kind == TKind && header.dataSize >= sizeof(T))
            {
                return cast<T>();
            }
            return nullptr;
        }
    };

    struct PingPacket
    {
        static constexpr PacketKind kind = PacketKind::ping;
        size_t size() const { return sizeof(PingPacket); }

        uint32_t gameCommandIndex{};
        uint32_t tick{};
        uint32_t srand0{};
        uint32_t srand1{};
        // Server time in milliseconds when this ping was sent. The client echoes it back
        // unchanged in its PongPacket so the server can measure the round trip time.
        uint32_t timestamp{};
        // The last round trip time the server measured for the client receiving this ping,
        // so that the client can display its own latency.
        uint32_t rttMs{};
        // Centre of the host's main view in world coordinates, -1 without one ("jump to the
        // other player").
        int32_t viewX{ -1 };
        int32_t viewY{ -1 };
    };

    struct PongPacket
    {
        static constexpr PacketKind kind = PacketKind::pong;
        size_t size() const { return sizeof(PongPacket); }

        // Echoed straight back from the PingPacket that triggered this pong.
        uint32_t timestamp{};
        // The client's own scenario tick and rng state at the moment it answered.
        uint32_t tick{};
        uint32_t srand0{};
        uint32_t srand1{};
        // Centre of the client's main view in world coordinates, -1 without one.
        int32_t viewX{ -1 };
        int32_t viewY{ -1 };
        // The client's newest world checksum (DesyncGuard, every kWorldSumInterval ticks):
        // tile elements without previews, cash of company 0, number of vehicles. 0 = none yet.
        uint32_t sumTick{};
        uint32_t sumElements{};
        int64_t sumMoney{};
        uint32_t sumVehicles{};
    };

    struct ConnectPacket
    {
        static constexpr PacketKind kind = PacketKind::connect;
        size_t size() const { return sizeof(ConnectPacket); }

        uint16_t version{};
        char name[32]{};
    };

    enum class ConnectionResult
    {
        success,
        error,
    };

    struct ConnectResponsePacket
    {
        static constexpr PacketKind kind = PacketKind::connectResponse;
        size_t size() const { return sizeof(ConnectResponsePacket); }

        ConnectionResult result;
        char message[256]{};
    };

    // The most mods one ModListPacket can name; worlds with more fall back to sending all.
    constexpr uint16_t kMaxModListEntries = 240;

    struct RequestStatePacket
    {
        static constexpr PacketKind kind = PacketKind::requestState;
        size_t size() const { return sizeof(RequestStatePacket); }

        uint32_t cookie{};
        // 0: "send me the world". 1: answer to a ModListPacket with the same cookie; bit i of
        // `missing` set means entry i of that list is not installed here and has to be packed.
        uint8_t phase{};
        uint8_t reserved{};
        uint16_t count{};
        uint8_t missing[(kMaxModListEntries + 7) / 8]{};
    };

    struct ModListPacket
    {
        static constexpr PacketKind kind = PacketKind::modList;
        size_t size() const { return offsetof(ModListPacket, headers) + count * sizeof(ObjectHeader); }

        uint32_t cookie{};
        uint16_t count{};
        ObjectHeader headers[kMaxModListEntries]{};
    };
    static_assert(sizeof(ModListPacket) <= kMaxPacketDataSize);

    struct RequestStateResponse
    {
        static constexpr PacketKind kind = PacketKind::requestStateResponse;
        size_t size() const { return sizeof(RequestStateResponse); }

        uint32_t cookie{};
        uint32_t totalSize{};
        uint16_t numChunks{};
    };

    struct RequestStateResponseChunk
    {
        static constexpr PacketKind kind = PacketKind::requestStateResponseChunk;
        size_t size() const { return reinterpret_cast<size_t>(this->data + dataSize) - reinterpret_cast<size_t>(this); }

        uint32_t cookie{};
        uint16_t index{};
        uint32_t offset{};
        uint32_t dataSize{};
        uint8_t data[kMaxPacketDataSize - 14]{};
    };
    static_assert(sizeof(RequestStateResponseChunk) == kMaxPacketDataSize);

    /**
     * Extra state on top of S5 that we want to send over network
     */
    struct ExtraState
    {
        uint32_t gameCommandIndex{};
        uint32_t tick;
    };

    // The sender counts the terminating zero into `length` (size() + 1), so taking `length`
    // characters at face value hands every receiver a string that ends in '\0' - and the
    // server's relay adds a second one. Text comparisons on chat messages then fail even
    // though the log shows the right words. Stop at the first zero, and never read past the
    // buffer whatever `length` claims.
    inline std::string_view chatText(const char* text, uint16_t length, size_t capacity)
    {
        const size_t limit = length < capacity ? length : capacity;
        size_t end = 0;
        while (end < limit && text[end] != '\0')
        {
            end++;
        }
        return std::string_view(text, end);
    }

    struct SendChatMessage
    {
        static constexpr PacketKind kind = PacketKind::sendChatMessage;
        size_t size() const { return reinterpret_cast<size_t>(this->text + length) - reinterpret_cast<size_t>(this); }

        uint16_t length{};
        char text[2048]{};

        std::string_view getText() const
        {
            return chatText(text, length, sizeof(text));
        }
    };
    static_assert(sizeof(SendChatMessage) <= kMaxPacketDataSize);

    struct ReceiveChatMessage
    {
        static constexpr PacketKind kind = PacketKind::receiveChatMessage;
        size_t size() const { return reinterpret_cast<size_t>(this->text + length) - reinterpret_cast<size_t>(this); }

        client_id_t sender{};
        uint16_t length{};
        char text[2048]{};

        std::string_view getText() const
        {
            return chatText(text, length, sizeof(text));
        }
    };
    static_assert(sizeof(SendChatMessage) <= kMaxPacketDataSize);

    struct GameCommandPacket
    {
        static constexpr PacketKind kind = PacketKind::gameCommand;
        size_t size() const { return sizeof(GameCommandPacket); }

        uint32_t index{};
        uint32_t tick{};
        CompanyId company{};
        OpenLoco::GameCommands::registers regs;
        // What the command returned on the host. The client compares it against its own
        // result and can then report a divergence at the exact command that caused it,
        // instead of waiting for the rng to drift far enough apart to notice.
        uint32_t result{};
        // Who issued the command: 0 the host, otherwise the client id. Both players share one
        // company, so without it a client cannot tell its own purchases from the other's.
        client_id_t sender{};
    };
#pragma pack(pop)
}
