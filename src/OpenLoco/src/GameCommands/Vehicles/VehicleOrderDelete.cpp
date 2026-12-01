#include <OpenLoco/Diagnostics/Logging.h>
#include "VehicleOrderDelete.h"
#include "Entities/EntityManager.h"
#include "GameCommands/GameCommands.h"
#include "Ui/WindowManager.h"
#include "Vehicles/OrderManager.h"
#include "Vehicles/Orders.h"
#include "Vehicles/Vehicle.h"
#include "Vehicles/VehicleHead.h"

namespace OpenLoco::GameCommands
{
    // 0x0047057A
    static uint32_t vehicleOrderDelete(const VehicleOrderDeleteArgs& args, uint8_t flags)
    {
        auto* head = EntityManager::get<Vehicles::VehicleHead>(args.head);
        if (head == nullptr)
        {
            return GameCommands::kFailure;
        }

        GameCommands::setPosition(head->position);
        if (!(flags & GameCommands::Flags::apply))
        {
            return 0;
        }

        // Multiplayer edition (v4.10): only an offset that still starts the order the player
        // clicked (OrderManager.h). If the table moved, the same order is looked up by content.
        auto offset = args.orderOffset;
        const auto rawHere = Vehicles::OrderManager::rawOrderAt(*head, offset);
        if (args.expectedRaw && (!rawHere || *rawHere != *args.expectedRaw))
        {
            const auto moved = Vehicles::OrderManager::findRawOrder(*head, *args.expectedRaw, offset);
            if (!moved)
            {
                Diagnostics::Logging::info("ORDER-OFFSET: delete refused, vehicle {} has no such order any more (offset {})", enumValue(head->id), offset);
                return kFailure;
            }
            Diagnostics::Logging::info("ORDER-OFFSET: delete of vehicle {}: order moved from offset {} to {}", enumValue(head->id), offset, *moved);
            offset = *moved;
        }
        else if (!rawHere)
        {
            Diagnostics::Logging::info("ORDER-OFFSET: delete refused, offset {} does not start an order of vehicle {}", offset, enumValue(head->id));
            return kFailure;
        }
        Ui::WindowManager::invalidateOrderPageByVehicleNumber(enumValue(head->id));

        Vehicles::OrderManager::deleteOrder(head, static_cast<uint16_t>(offset));

        return 0;
    }

    void vehicleOrderDelete(registers& regs)
    {
        regs.ebx = vehicleOrderDelete(VehicleOrderDeleteArgs(regs), regs.bl);
    }
}
