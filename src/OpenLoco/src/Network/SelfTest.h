#pragma once

#include <cstdint>
#include <string_view>

// Scripted two-instance test of the multiplayer mode, started with --selftest on both the
// host and the client command line. It replays the situations that have caused desyncs
// before - orphaned construction previews, signals built and removed from either side -
// without anyone at the controls, and finishes by having both instances save their world
// at the same tick so that `openloco compare` can check the two files against each other.
//
// The instances coordinate through ordinary chat messages, so the network protocol is
// unchanged. Without --selftest none of this does anything.
namespace OpenLoco::Network::SelfTest
{
    bool isEnabled();

    // Once per frame, outside the simulation - the same place player input comes from.
    void update();

    // At the end of every simulated tick, on host and client alike.
    void onTickEnd(uint32_t tick);

    // Every chat message, including the instance's own ones echoed back by the server.
    void onChatMessage(std::string_view message);
}
