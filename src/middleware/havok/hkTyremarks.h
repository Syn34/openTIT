// hkpTyremarksInfo: the skid marks a vehicle leaves. Each wheel keeps a ring of the
// last N mark points (the left and right edge of the tyre on the ground); the w of each
// edge is the mark's strength, 0..255.
#pragma once
#include <vector>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkVehicle.h"

namespace hk::vehicle {

// hkpTyremarkPoint
struct TyremarkPoint {
    ape::Vec4 pointLeft{};    // +0x00
    ape::Vec4 pointRight{};   // +0x10

    float strength() const { return pointRight.w; }
};

// hkpTyremarksWheel: one wheel's ring of points; `currentPosition` is the slot the next
// point goes into (so also the oldest one).
class TyremarksWheel : public ReferencedObject {
public:
    explicit TyremarksWheel(int numPoints) : m_numPoints(numPoints), m_tyremarkPoints(numPoints) {}

    int m_currentPosition = 0;                    // +0x08
    int m_numPoints;                              // +0x0C
    std::vector<TyremarkPoint> m_tyremarkPoints;  // +0x10
};

class TyremarksInfo : public ReferencedObject {
public:
    // One ring of `maxNumTyremarks` empty points per wheel of the vehicle.
    TyremarksInfo(const VehicleData& data, int maxNumTyremarks);
    ~TyremarksInfo() override;

    // Adds a point to every wheel whose mark is visible now or was at the last point
    // (so a mark ends with one zero-strength point). The points sit on the contact,
    // lifted 5 cm along the normal, spanning the wheel's width along the chassis' right
    // axis, and moved by this step's chassis motion; the strength grows from 0 at
    // m_minTyremarkEnergy to 255 at m_maxTyremarkEnergy of skid energy.
    void updateTyremarksInfo(float timestep, const VehicleInstance& vehicle);
    // The wheel's points, oldest first (`stripsOut` has room for the ring).
    void getWheelTyremarksStrips(const VehicleInstance& vehicle, int wheel, TyremarkPoint* stripsOut) const;

    float m_minTyremarkEnergy = 0.0f;              // +0x08
    float m_maxTyremarkEnergy = 0.0f;              // +0x0C
    std::vector<TyremarksWheel*> m_tyremarksWheel; // +0x10
};

} // namespace hk::vehicle
