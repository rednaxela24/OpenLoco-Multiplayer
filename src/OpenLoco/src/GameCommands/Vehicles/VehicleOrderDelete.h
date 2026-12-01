#pragma once

#include "GameCommands/GameCommands.h"
#include <optional>

namespace OpenLoco::GameCommands
{
    struct VehicleOrderDeleteArgs
    {
        static constexpr auto command = GameCommand::vehicleOrderDelete;

        VehicleOrderDeleteArgs() = default;
        explicit VehicleOrderDeleteArgs(const registers& regs)
            : head(EntityId(regs.di))
            , orderOffset(regs.edx)
        {
            if (regs.ebp == kRawMarker)
            {
                expectedRaw = static_cast<uint64_t>(static_cast<uint32_t>(regs.eax)) | (static_cast<uint64_t>(static_cast<uint32_t>(regs.ecx)) << 32);
            }
        }

        EntityId head;
        uint32_t orderOffset;
        // Multiplayer edition (v4.10, network version 14): the order the player meant, so the
        // command still deletes the right one when the table moved before it ran (see
        // OrderManager::rawOrderAt). Travels in eax/ecx, marked by ebp.
        std::optional<uint64_t> expectedRaw;
        static constexpr int32_t kRawMarker = 0x4F524431; // "ORD1"

        explicit operator registers() const
        {
            registers regs;
            regs.di = enumValue(head);
            regs.edx = orderOffset;
            if (expectedRaw)
            {
                regs.eax = static_cast<int32_t>(static_cast<uint32_t>(*expectedRaw));
                regs.ecx = static_cast<int32_t>(static_cast<uint32_t>(*expectedRaw >> 32));
                regs.ebp = kRawMarker;
            }
            return regs;
        }
    };

    void vehicleOrderDelete(registers& regs);
}
