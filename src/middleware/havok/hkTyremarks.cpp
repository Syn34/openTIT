// hkpTyremarksInfo; see hkTyremarks.h.
#include "middleware/havok/hkTyremarks.h"

#include <algorithm>

#include "sly/physics/PhysicsWorld.h"

namespace hk::vehicle {

// @func 0x009FE8B0 hkpTyremarksInfo::hkpTyremarksInfo
TyremarksInfo::TyremarksInfo(const VehicleData& data, int maxNumTyremarks)
{
    m_tyremarksWheel.reserve(data.numWheels);
    for (int wheel = 0; wheel < data.numWheels; ++wheel)
        m_tyremarksWheel.push_back(new TyremarksWheel(maxNumTyremarks));
}

TyremarksInfo::~TyremarksInfo()
{
    for (TyremarksWheel* wheel : m_tyremarksWheel)
        wheel->removeReference();
}

// @func 0x009FEB90 hkpTyremarksInfo::updateTyremarksInfo
void TyremarksInfo::updateTyremarksInfo(float timestep, const VehicleInstance& vehicle)
{
    constexpr float kLift = 0.05f;
    constexpr float kMaxStrength = 255.0f;

    const sly::physics::Body& chassis = *vehicle.m_chassis;
    const ape::Vec3& velocity = chassis.LinearVelocity();
    const ape::Vec3 offset{velocity.x * timestep, velocity.y * timestep, velocity.z * timestep, 0.0f};

    // The chassis' right axis in world space.
    const VehicleData& data = *vehicle.m_data;
    const float* right = data.chassisOrientation[2];
    const ape::Matrix34& frame = chassis.Transform();
    const ape::Vec3 rightWs{
        right[0] * frame.xAxis.x + right[1] * frame.yAxis.x + right[2] * frame.zAxis.x,
        right[0] * frame.xAxis.y + right[1] * frame.yAxis.y + right[2] * frame.zAxis.y,
        right[0] * frame.xAxis.z + right[1] * frame.yAxis.z + right[2] * frame.zAxis.z,
        0.0f,
    };

    for (int wheel = 0; wheel < data.numWheels; ++wheel) {
        const VehicleInstance::WheelInfo& info = vehicle.m_wheelsInfo[wheel];

        float strength = 0.0f;
        const float energy = info.skidEnergyDensity - m_minTyremarkEnergy;
        if (energy > 0.0f)
            strength = std::min(energy * (kMaxStrength / (m_maxTyremarkEnergy - m_minTyremarkEnergy)), kMaxStrength);

        const float halfWidth = data.wheelWidths[wheel] * 0.5f;
        const ape::Vec3& p = info.contactPosition;
        const ape::Vec3& n = info.contactNormal;
        const ape::Vec3 centre{p.x + n.x * kLift + offset.x, p.y + n.y * kLift + offset.y,
                               p.z + n.z * kLift + offset.z, 0.0f};

        TyremarkPoint point;
        point.pointLeft = {centre.x - rightWs.x * halfWidth, centre.y - rightWs.y * halfWidth,
                           centre.z - rightWs.z * halfWidth, strength};
        point.pointRight = {centre.x + rightWs.x * halfWidth, centre.y + rightWs.y * halfWidth,
                            centre.z + rightWs.z * halfWidth, strength};

        TyremarksWheel& ring = *m_tyremarksWheel[wheel];
        const int previous = (ring.m_currentPosition + ring.m_numPoints - 1) % ring.m_numPoints;
        if (strength == 0.0f && ring.m_tyremarkPoints[previous].strength() == 0.0f)
            continue;
        ring.m_tyremarkPoints[ring.m_currentPosition] = point;
        ring.m_currentPosition = (ring.m_currentPosition + 1) % ring.m_numPoints;
    }
}

// @func 0x009FE620 hkpTyremarksInfo::getWheelTyremarksStrips
void TyremarksInfo::getWheelTyremarksStrips(const VehicleInstance& /*vehicle*/, int wheel,
                                            TyremarkPoint* stripsOut) const
{
    const TyremarksWheel& ring = *m_tyremarksWheel[wheel];
    for (int i = 0; i < ring.m_numPoints; ++i)
        stripsOut[i] = ring.m_tyremarkPoints[(ring.m_currentPosition + i) % ring.m_numPoints];
}

} // namespace hk::vehicle
