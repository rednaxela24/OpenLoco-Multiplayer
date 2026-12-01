#pragma once
#include "Entities/EntityManager.h"
#include "Types.hpp"
#include <string>

namespace OpenLoco
{
    struct Company;
}

namespace OpenLoco::Vehicles
{
    struct VehicleHead;
    struct Car;
    struct TrackAndDirection;
}

namespace OpenLoco::VehicleManager
{
    using VehicleList = EntityManager::EntityList<EntityManager::EntityListIterator<Vehicles::VehicleHead>, EntityManager::EntityListType::vehicleHead>;

    void update();

    /**
     * Cheap checksum over the vehicle heads, for the desync trace in tickLogic. It compares
     * actual game state rather than just the rng, because the rng only diverges once a
     * difference happens to reach a random draw - the underlying state can already have
     * been apart for a long time by then.
     */
    /**
      * Drops every local vehicle placement preview. A vehicle carrying the ghost flag is a
      * cursor preview: it exists only on the machine whose player is hovering, and it is
      * re-created every frame. A replicated command runs a tick after the click, by which
      * time the preview is back - so the placing instance sees the vehicle as already
      * positioned and rejects the placement, while every other instance accepts it.
      */
    void removeGhostPlacements();

    uint32_t computeStateChecksum();

    /**
     * Human readable companion to computeStateChecksum: lists the vehicle heads so a
     * checksum mismatch can be traced to the individual vehicle that differs, instead of
     * only telling us that something does. Bounded in length - this runs every tick.
     */
    std::string describeState();
    void updateMonthly();
    void updateDaily();
    void determineAvailableVehicles(Company& company);
    uint16_t determineAvailableVehicleTypes(const Company& company);
    void resetIfHeadingForStation(const StationId stationId);
    void deleteTrain(Vehicles::VehicleHead& head);
    void deleteCar(Vehicles::Car& car);

    enum class PlaceDownResult
    {
        Okay,
        Unk0,
        Unk1
    };

    PlaceDownResult placeDownVehicle(Vehicles::VehicleHead* const head, const coord_t x, const coord_t y, const uint8_t baseZ, const Vehicles::TrackAndDirection& trackAndDirection, const uint16_t initialSubPosition);
}
