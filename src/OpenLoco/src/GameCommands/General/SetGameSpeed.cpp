#include "SetGameSpeed.h"
#include "GameCommands/GameCommands.h"
#include "Logging.h"
#include "SceneManager.h"

using namespace OpenLoco::Diagnostics;

namespace OpenLoco::GameCommands
{
    static uint32_t setGameSpeed(const GameSpeed speed, const uint8_t flags)
    {
        if (speed > GameSpeed::MAX)
        {
            return kFailure;
        }

        // Every game command runs twice: first as a query with the apply flag cleared to
        // find out whether it would succeed, and only then for real. This one changed the
        // speed on BOTH passes, so the mere query already altered game state - see
        // togglePause for how it is supposed to be done. In a networked game that meant the
        // local query pass, the replicated execution and the unpause side effect in
        // doCommandForReal all wrote the speed in turn, three times per click.
        if ((flags & Flags::apply) == 0)
        {
            return 0;
        }

        Logging::info("NET-SPEED: {} sets game speed {} -> {}",
            SceneManager::isNetworked() ? (SceneManager::isNetworkHost() ? "host" : "client") : "singleplayer",
            static_cast<int>(SceneManager::getGameSpeed()), static_cast<int>(speed));

        SceneManager::setGameSpeed(speed);
        return 0;
    }

    void setGameSpeed(registers& regs)
    {
        SetGameSpeedArgs args(regs);
        regs.ebx = GameCommands::setGameSpeed(args.newSpeed, regs.bl);
    }
}
