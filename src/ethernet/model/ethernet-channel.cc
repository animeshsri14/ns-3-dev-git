/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "ethernet-channel.h"

#include "ethernet-net-device.h"

#include "ns3/log.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"

#include <algorithm>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("EthernetChannel");
NS_OBJECT_ENSURE_REGISTERED(EthernetChannel);

TypeId
EthernetChannel::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::EthernetChannel")
            .SetParent<Channel>()
            .SetGroupName("Ethernet")
            .AddConstructor<EthernetChannel>()
            .AddAttribute("DataRate",
                          "Line rate advertised to devices connected to this channel.",
                          DataRateValue(DataRate("1Gbps")),
                          MakeDataRateAccessor(&EthernetChannel::m_bps),
                          MakeDataRateChecker())
            .AddAttribute("Delay",
                          "One-way propagation delay.",
                          TimeValue(NanoSeconds(0)),
                          MakeTimeAccessor(&EthernetChannel::m_delay),
                          MakeTimeChecker());
    return tid;
}

// Construction / destruction

EthernetChannel::EthernetChannel()
    : Channel(),
      m_activePropagations(0),
      m_state(EthernetWireState::IDLE)
{
    NS_LOG_FUNCTION(this);
}

EthernetChannel::~EthernetChannel()
{
    NS_LOG_FUNCTION(this);
    m_deviceList.clear();
}

// Device management

int32_t
EthernetChannel::Attach(Ptr<EthernetNetDevice> device)
{
    NS_LOG_FUNCTION(this << device);
    NS_ASSERT(device);

    m_deviceList.emplace_back(device);
    return static_cast<int32_t>(m_deviceList.size() - 1);
}

bool
EthernetChannel::Detach(Ptr<EthernetNetDevice> device)
{
    NS_LOG_FUNCTION(this << device);
    NS_ASSERT(device);

    for (auto& rec : m_deviceList)
    {
        if (rec.device == device)
        {
            if (!rec.active)
            {
                NS_LOG_WARN("Detach(): device is already inactive.");
                return false;
            }
            rec.active = false;
            return true;
        }
    }
    NS_LOG_WARN("Detach(): device not found in channel list.");
    return false;
}

bool
EthernetChannel::Detach(uint32_t deviceId)
{
    NS_LOG_FUNCTION(this << deviceId);

    if (deviceId >= m_deviceList.size())
    {
        NS_LOG_ERROR("Detach(): device ID " << deviceId << " out of range.");
        return false;
    }

    if (!m_deviceList[deviceId].active)
    {
        NS_LOG_WARN("Detach(): device " << deviceId << " is already inactive.");
        return false;
    }

    m_deviceList[deviceId].active = false;

    const auto txIt =
        std::find_if(m_activeTransmissions.begin(),
                     m_activeTransmissions.end(),
                     [deviceId](const EthernetTransmitRec& rec) { return rec.srcId == deviceId; });
    if (txIt != m_activeTransmissions.end())
    {
        NS_LOG_WARN("Detach(): device " << deviceId << " detached while transmitting.");
    }

    return true;
}

bool
EthernetChannel::Reattach(Ptr<EthernetNetDevice> device)
{
    NS_LOG_FUNCTION(this << device);
    NS_ASSERT(device);

    for (auto& rec : m_deviceList)
    {
        if (rec.device == device)
        {
            if (rec.active)
            {
                NS_LOG_WARN("Reattach(): device is already active.");
                return false;
            }
            rec.active = true;
            return true;
        }
    }
    NS_LOG_WARN("Reattach(): device not found in channel list.");
    return false;
}

bool
EthernetChannel::Reattach(uint32_t deviceId)
{
    NS_LOG_FUNCTION(this << deviceId);

    if (deviceId >= m_deviceList.size())
    {
        NS_LOG_ERROR("Reattach(): device ID " << deviceId << " out of range.");
        return false;
    }

    if (m_deviceList[deviceId].active)
    {
        NS_LOG_WARN("Reattach(): device " << deviceId << " is already active.");
        return false;
    }

    m_deviceList[deviceId].active = true;
    return true;
}

// Transmission control

bool
EthernetChannel::TransmitStart(Ptr<const Packet> p, uint32_t srcId, bool fullDuplex)
{
    NS_LOG_FUNCTION(this << p << srcId << fullDuplex);
    NS_LOG_INFO("UID " << p->GetUid() << " from device " << srcId);

    if (!IsActive(srcId))
    {
        NS_LOG_ERROR("TransmitStart(): source device " << srcId << " is not active.");
        return false;
    }

    if (!fullDuplex && IsBusy())
    {
        NS_LOG_WARN("TransmitStart(): medium busy; half-duplex request rejected.");
        return false;
    }

    const auto existingTx =
        std::find_if(m_activeTransmissions.begin(),
                     m_activeTransmissions.end(),
                     [srcId](const EthernetTransmitRec& rec) { return rec.srcId == srcId; });
    if (existingTx != m_activeTransmissions.end())
    {
        NS_LOG_ERROR("TransmitStart(): source device " << srcId << " already has an active TX.");
        return false;
    }

    m_activeTransmissions.emplace_back(p, srcId);
    UpdateState();

    NS_LOG_LOGIC("Medium → TRANSMITTING");
    return true;
}

bool
EthernetChannel::TransmitEnd(uint32_t srcId)
{
    NS_LOG_FUNCTION(this << srcId);

    const auto txIt =
        std::find_if(m_activeTransmissions.begin(),
                     m_activeTransmissions.end(),
                     [srcId](const EthernetTransmitRec& rec) { return rec.srcId == srcId; });
    NS_ASSERT_MSG(txIt != m_activeTransmissions.end(),
                  "TransmitEnd() called for a source with no active transmission.");

    Ptr<const Packet> packet = txIt->packet;
    Ptr<EthernetNetDevice> srcDev = m_deviceList[srcId].device;

    NS_LOG_INFO("UID " << packet->GetUid() << " end-of-frame.");
    m_activeTransmissions.erase(txIt);
    ++m_activePropagations;
    UpdateState();

    const bool srcActive = IsActive(srcId);
    if (!srcActive)
    {
        NS_LOG_ERROR("TransmitEnd(): source device " << srcId << " detached before TX completed.");
    }

    // Deliver to every other active device after the propagation delay.
    for (const auto& rec : m_deviceList)
    {
        if (rec.IsActive() && rec.device != srcDev)
        {
            Simulator::ScheduleWithContext(rec.device->GetNode()->GetId(),
                                           m_delay,
                                           &EthernetNetDevice::Receive,
                                           rec.device,
                                           packet,
                                           srcDev);
        }
    }

    Simulator::Schedule(m_delay, &EthernetChannel::PropagationCompleteEvent, this);
    return srcActive;
}

void
EthernetChannel::PropagationCompleteEvent()
{
    NS_LOG_FUNCTION(this);
    NS_ASSERT_MSG(m_activePropagations > 0,
                  "PropagationCompleteEvent() called with no active propagations.");
    --m_activePropagations;
    UpdateState();
    if (m_state == EthernetWireState::IDLE)
    {
        NS_LOG_LOGIC("Medium → IDLE");
    }
}

// Queries

bool
EthernetChannel::IsBusy() const
{
    return m_state != EthernetWireState::IDLE;
}

bool
EthernetChannel::IsActive(uint32_t deviceId) const
{
    if (deviceId >= m_deviceList.size())
    {
        return false;
    }
    return m_deviceList[deviceId].active;
}

EthernetWireState
EthernetChannel::GetState() const
{
    return m_state;
}

DataRate
EthernetChannel::GetDataRate() const
{
    return m_bps;
}

Time
EthernetChannel::GetDelay() const
{
    return m_delay;
}

uint32_t
EthernetChannel::GetNumActDevices() const
{
    uint32_t n = 0;
    for (const auto& rec : m_deviceList)
    {
        if (rec.active)
        {
            ++n;
        }
    }
    return n;
}

std::size_t
EthernetChannel::GetNDevices() const
{
    return m_deviceList.size();
}

Ptr<NetDevice>
EthernetChannel::GetDevice(std::size_t i) const
{
    return GetEthernetDevice(i);
}

Ptr<EthernetNetDevice>
EthernetChannel::GetEthernetDevice(std::size_t i) const
{
    NS_ASSERT_MSG(i < m_deviceList.size(), "GetEthernetDevice(): index " << i << " out of range.");
    return m_deviceList[i].device;
}

int32_t
EthernetChannel::GetDeviceNum(Ptr<EthernetNetDevice> device) const
{
    int32_t id = 0;
    for (const auto& rec : m_deviceList)
    {
        if (rec.device == device)
        {
            return rec.active ? id : -2;
        }
        ++id;
    }
    return -1;
}

void
EthernetChannel::UpdateState()
{
    if (!m_activeTransmissions.empty())
    {
        m_state = EthernetWireState::TRANSMITTING;
        return;
    }

    if (m_activePropagations > 0)
    {
        m_state = EthernetWireState::PROPAGATING;
        return;
    }

    m_state = EthernetWireState::IDLE;
}

} // namespace ns3
