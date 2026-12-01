#pragma once

#include "LabelFrame.h"
#include "Types.hpp"
#include "Vehicles/Orders.h"
#include <OpenLoco/Engine/World.hpp>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace OpenLoco::Vehicles
{
    struct VehicleHead;

    struct OrderRingView
    {
    public:
        struct Iterator
        {
        private:
            Order* _beginOrderTable;
            Order* _currentOrder;
            bool _hasLooped = false;

        public:
            Iterator(Order* beginOrderTable, Order* currentOrder)
                : _beginOrderTable(beginOrderTable)
                , _currentOrder(currentOrder)
            {
                // Prevent empty tables looping
                if (_currentOrder->getType() == OrderType::End)
                {
                    _hasLooped = true;
                }
            }

            Iterator& operator++();

            Iterator operator++(int)
            {
                Iterator res = *this;
                ++(*this);
                return res;
            }

            Iterator operator+(int32_t amount) const
            {
                Iterator res = *this;
                while (amount-- != 0)
                {
                    res++;
                }
                return res;
            }

            bool operator==(Iterator other) const
            {
                return _currentOrder == other._currentOrder && (_hasLooped || other._hasLooped);
            }

            Order& operator*()
            {
                return *_currentOrder;
            }

            const Order& operator*() const
            {
                return *_currentOrder;
            }

            Order* operator->()
            {
                return _currentOrder;
            }

            const Order* operator->() const
            {
                return _currentOrder;
            }

            // iterator traits
            using difference_type = std::ptrdiff_t;
            using value_type = Order;
            using pointer = const Order*;
            using reference = const Order&;
            using iterator_category = std::forward_iterator_tag;
        };

    private:
        uint32_t _beginTableOffset;
        uint32_t _currentOrderOffset;

    public:
        // currentOrderOffset is relative to beginTableOffset and is where the ring will begin and end
        OrderRingView(uint32_t beginTableOffset, uint32_t currentOrderOffset = 0)
            : _beginTableOffset(beginTableOffset)
            , _currentOrderOffset(currentOrderOffset)
        {
        }

        OrderRingView::Iterator begin() const;
        OrderRingView::Iterator end() const;

        Order* atIndex(const uint8_t index) const;
    };
}

namespace OpenLoco::Vehicles::OrderManager
{
    struct NumDisplayFrame
    {
        uint32_t orderOffset; // 0x0
        LabelFrame frame;     // 0x4
        uint8_t lineNumber;   // 0x24
    };

    Order* orders();
    uint32_t& orderTableLength();

    void shiftOrdersLeft(const uint32_t offsetToShiftTowards, const int16_t sizeToShiftBy);
    void shiftOrdersRight(const uint32_t offsetToShiftFrom, const int16_t sizeToShiftBy);
    void reoffsetVehicleOrderTables(const uint32_t removeOrderTableOffset, const int16_t sizeOfRemovedOrderTable);

    bool spaceLeftInGlobalOrderTableForOrder(const Order* order);
    bool spaceLeftInVehicleOrderTable(VehicleHead* head);
    void insertOrder(VehicleHead* head, uint16_t orderOffset, const Order* order);

    void deleteOrder(VehicleHead* head, uint16_t orderOffset);

    // Multiplayer edition (v4.10): the order commands carry an offset into the vehicle's
    // table that the window computed when the player clicked; the command runs a few ticks
    // later. Clicks in quick succession (or the other player editing the same route) moved the
    // orders in between, and an offset that no longer starts an order was taken anyway: delete
    // cut an order in half (left over bytes read as a new order - "load chemicals" on a bus that
    // could not be removed), order up looped forever (the game froze). These say whether an
    // offset still starts an order (not the end marker) and find an order by its content.
    std::optional<uint64_t> rawOrderAt(const VehicleHead& head, uint32_t relativeOffset);
    std::optional<uint32_t> findRawOrder(const VehicleHead& head, uint64_t raw, uint32_t nearRelativeOffset);
    void zeroUnusedOrderTable();
    void reset();
    void freeOrders(VehicleHead* const head);
    void allocateOrders(VehicleHead& head);

    std::pair<World::Pos3, std::string> generateOrderUiStringAndLoc(uint32_t orderOffset, uint8_t orderNum);
    void generateNumDisplayFrames(Vehicles::VehicleHead* head);
    std::span<const NumDisplayFrame> displayFrames();
    // Drops the cached label frames. They hold raw offsets into the global order table, so
    // anything that moves that table behind the ui's back leaves them pointing at the middle
    // of some other order - and the drawing code then reads a garbage order type.
    void clearNumDisplayFrames();
    uint16_t reverseVehicleOrderTable(uint16_t tableOffset, uint16_t orderOfInterest);
    uint8_t swapAdjacentOrders(Order& a, Order& b);
    void removeOrdersForStation(const StationId stationId);
    void fixCorruptWaypointOrders();
}
