#pragma once

#include "GameCommands/GameCommands.h"

namespace OpenLoco::GameCommands
{
    struct ChangeLoanArgs
    {
        static constexpr auto command = GameCommand::changeLoan;
        ChangeLoanArgs() = default;
        explicit ChangeLoanArgs(const registers& regs)
            : newLoan(regs.edx)
            , autopay(regs.ecx == 1 || regs.ecx == 2 ? static_cast<uint8_t>(regs.ecx) : 0)
        {
        }

        currency32_t newLoan;
        // Multiplayer edition (v4.8, network version 12): the "pay back automatically" box.
        // It used to be flipped straight in the company from the window - only on the machine
        // where it was clicked, so only that machine repaid the loan each month and the money
        // drifted apart. Now it travels with this command: 0 = unchanged, 1 = off, 2 = on.
        // Any other ecx (kDefaultRegValue from older callers) means unchanged.
        uint8_t autopay = 0;

        explicit operator registers() const
        {
            registers regs;
            regs.edx = newLoan;
            if (autopay != 0)
            {
                regs.ecx = autopay;
            }
            return regs;
        }
    };

    void changeLoan(registers& regs);
}
