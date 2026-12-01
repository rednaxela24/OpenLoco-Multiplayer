#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <string_view>

// Desync detection, snapshots and automatic resync.
//
// The old check compared the client's rng with the server's only when the client happened
// to stand on exactly the tick a ping reported. A client runs a few ticks behind almost all
// the time, so that hardly ever happened: in the first internet game the worlds had parted
// at tick ~73195 and the check fired at 76351, more than a minute later.
//
// Both sides now remember their rng state at the end of each of the last ticks. The
// server checks every pong (which already carries the client's tick and rng) against its
// own history; the client checks every ping against its history, or later, once it reaches
// that tick. No protocol change.
//
// On a mismatch the server picks a tick a little ahead and tells the client through a chat
// control message ("SYS SNAPSHOT <tick>"). Both save their world at exactly that tick, so
// `openloco compare` can show what differs. Then the client pulls a fresh world.
namespace OpenLoco::Network::DesyncGuard
{
    struct RngState
    {
        uint32_t srand0;
        uint32_t srand1;
    };

    // At the end of every simulated tick of a networked game.
    void onTickEnd(uint32_t tick, uint32_t srand0, uint32_t srand1);

    // World checksum, taken at the end of every kWorldSumInterval-th tick. The rng only shows
    // a desync once the worlds draw a different number of values; in the first and fourth
    // internet game the element count parted hundreds to thousands of ticks earlier.
    constexpr uint32_t kWorldSumInterval = 32;
    struct WorldSum
    {
        uint32_t elements{};
        int64_t money{};
        uint32_t vehicles{};
        bool operator==(const WorldSum&) const = default;
    };
    std::optional<WorldSum> lookupWorldSum(uint32_t tick);
    // The newest checksum and its tick, if any was taken since the world was loaded.
    std::optional<std::pair<uint32_t, WorldSum>> latestWorldSum();

    // The rng state this instance had at the end of that tick, if it is still remembered.
    std::optional<RngState> lookup(uint32_t tick);

    // The world was replaced (joined, resynced): everything remembered is from another world.
    void reset();

    // Server: start a snapshot round (once per detected desync, rate limited).
    void requestSnapshotAsHost(std::string_view reason);

    // Client: the local check found a mismatch.
    void onDesyncDetectedAsClient(uint32_t tick);

    // Chat control messages ("SYS ..."). Returns true if the message was one of ours.
    bool onChatMessage(std::string_view message);

    // Once per frame, outside the simulation.
    void update();

    // For the self test: how often a snapshot was saved / an automatic resync requested.
    uint32_t getSnapshotCount();
    uint32_t getAutoResyncCount();
}
