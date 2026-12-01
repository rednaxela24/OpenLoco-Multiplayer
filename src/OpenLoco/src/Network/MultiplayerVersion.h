#pragma once

// Version of the multiplayer build, shown on the title screen and in the first lines of every
// log so that two players can see at a glance whether they run the same thing.
//
// Written by gitlab\release.ps1 - do not edit by hand. A release sets it to "vX.Y"; right after
// publishing, the script sets it to "vX.Y-dev" so that later local builds cannot be mistaken for
// the released one. Since v3.5 the number simply counts releases and is independent of
// kNetworkVersion (Network.h). Only the network version decides who can play together; the
// title screen shows it next to this one as "(Netz N)".
namespace OpenLoco::Network
{
    constexpr const char* kMultiplayerVersion = "v1.0";
}
