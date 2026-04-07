/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "switch-port-queue-manager.h"

#include "ns3/ethernet-channel.h"
#include "ns3/ethernet-net-device.h"
#include "ns3/log.h"
#include "ns3/pointer.h"
#include "ns3/simulator.h"
#include "ns3/uinteger.h"

#include <algorithm>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("SwitchPortQueueManager");
NS_OBJECT_ENSURE_REGISTERED(SwitchPortQueueManager);
NS_OBJECT_ENSURE_REGISTERED(SwitchSingleQueuePort);
NS_OBJECT_ENSURE_REGISTERED(SwitchMultiQueuePort);

TypeId
SwitchPortQueueManager::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::SwitchPortQueueManager").SetParent<Object>().SetGroupName("SwitchedEthernet");
    return tid;
}

SwitchPortQueueManager::SwitchPortQueueManager()
    : m_state(PORT_FORWARDING),
      m_busy(false)
{
    NS_LOG_FUNCTION(this);
}

SwitchPortQueueManager::~SwitchPortQueueManager()
{
    NS_LOG_FUNCTION(this);
}

void
SwitchPortQueueManager::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_device = nullptr;
    m_dequeueEvent.Cancel();
    Object::DoDispose();
}

void
SwitchPortQueueManager::SetDevice(Ptr<NetDevice> device)
{
    NS_LOG_FUNCTION(this << device);
    m_device = device;
}

Ptr<NetDevice>
SwitchPortQueueManager::GetDevice() const
{
    return m_device;
}

bool
SwitchPortQueueManager::Enqueue(Ptr<const Packet> packet,
                                Mac48Address src,
                                Mac48Address dst,
                                uint16_t protocol,
                                uint8_t priority)
{
    NS_LOG_FUNCTION(this << packet << src << dst << protocol << static_cast<uint32_t>(priority));

    if (!m_device)
    {
        return false;
    }

    if (!IsForwarding())
    {
        return false;
    }

    QueueItem item;
    item.packet = packet->Copy();
    item.src = src;
    item.dst = dst;
    item.protocol = protocol;
    item.priority = priority;

    if (!DoEnqueue(item))
    {
        return false;
    }

    if (!m_busy)
    {
        ScheduleDequeue();
    }

    return true;
}

void
SwitchPortQueueManager::SetPortState(PortState state)
{
    NS_LOG_FUNCTION(this << static_cast<uint32_t>(state));
    m_state = state;
}

SwitchPortQueueManager::PortState
SwitchPortQueueManager::GetPortState() const
{
    return m_state;
}

bool
SwitchPortQueueManager::IsLearning() const
{
    return (m_state == PORT_LEARNING || m_state == PORT_FORWARDING);
}

bool
SwitchPortQueueManager::IsForwarding() const
{
    return m_state == PORT_FORWARDING;
}

Time
SwitchPortQueueManager::GetSerializationDelay(uint32_t bytes) const
{
    Ptr<EthernetNetDevice> eth = DynamicCast<EthernetNetDevice>(m_device);
    if (!eth)
    {
        return NanoSeconds(0);
    }

    Ptr<Channel> ch = eth->GetChannel();
    Ptr<EthernetChannel> ethChannel = DynamicCast<EthernetChannel>(ch);
    if (!ethChannel)
    {
        return NanoSeconds(0);
    }

    return ethChannel->GetDataRate().CalculateBitsTxTime(bytes * 8);
}

void
SwitchPortQueueManager::ScheduleDequeue()
{
    if (m_busy)
    {
        return;
    }

    m_busy = true;
    // Dispatch immediately; the actual serialization delay is applied
    // after the frame is dequeued and its real size is known.
    Simulator::ScheduleNow(&SwitchPortQueueManager::DequeueEvent, this);
}

void
SwitchPortQueueManager::DequeueEvent()
{
    QueueItem item;
    if (!Dequeue(item))
    {
        m_busy = false;
        return;
    }

    if (m_device)
    {
        bool ok = m_device->SendFrom(item.packet, item.src, item.dst, item.protocol);
        if (!ok)
        {
            NS_LOG_WARN("DequeueEvent(): SendFrom() failed on egress device.");
        }
    }

    Time txDelay = GetSerializationDelay(item.packet->GetSize());
    if (HasQueued())
    {
        Simulator::Schedule(txDelay, &SwitchPortQueueManager::DequeueEvent, this);
    }
    else
    {
        m_busy = false;
    }
}

// ---------------------------------------------------------------------------
// SwitchSingleQueuePort
// ---------------------------------------------------------------------------

TypeId
SwitchSingleQueuePort::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::SwitchSingleQueuePort")
            .SetParent<SwitchPortQueueManager>()
            .SetGroupName("SwitchedEthernet")
            .AddConstructor<SwitchSingleQueuePort>()
            .AddAttribute("MaxQueueSize",
                          "Maximum number of queued frames.",
                          UintegerValue(100),
                          MakeUintegerAccessor(&SwitchSingleQueuePort::SetMaxQueueSize,
                                               &SwitchSingleQueuePort::GetMaxQueueSize),
                          MakeUintegerChecker<uint32_t>());
    return tid;
}

SwitchSingleQueuePort::SwitchSingleQueuePort()
    : m_maxQueueSize(100)
{
    NS_LOG_FUNCTION(this);
}

SwitchSingleQueuePort::~SwitchSingleQueuePort()
{
    NS_LOG_FUNCTION(this);
}

void
SwitchSingleQueuePort::SetMaxQueueSize(uint32_t size)
{
    m_maxQueueSize = std::max(1u, size);
}

uint32_t
SwitchSingleQueuePort::GetMaxQueueSize() const
{
    return m_maxQueueSize;
}

bool
SwitchSingleQueuePort::DoEnqueue(const QueueItem& item)
{
    if (m_queue.size() >= m_maxQueueSize)
    {
        return false;
    }
    m_queue.push(item);
    return true;
}

bool
SwitchSingleQueuePort::Dequeue(QueueItem& item)
{
    if (m_queue.empty())
    {
        return false;
    }
    item = m_queue.front();
    m_queue.pop();
    return true;
}

bool
SwitchSingleQueuePort::HasQueued() const
{
    return !m_queue.empty();
}

// ---------------------------------------------------------------------------
// SwitchMultiQueuePort
// ---------------------------------------------------------------------------

TypeId
SwitchMultiQueuePort::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::SwitchMultiQueuePort")
            .SetParent<SwitchPortQueueManager>()
            .SetGroupName("SwitchedEthernet")
            .AddConstructor<SwitchMultiQueuePort>()
            .AddAttribute("NumQueues",
                          "Number of priority queues.",
                          UintegerValue(4),
                          MakeUintegerAccessor(&SwitchMultiQueuePort::SetNumQueues),
                          MakeUintegerChecker<uint32_t>())
            .AddAttribute("MaxQueueSize",
                          "Maximum number of frames per queue.",
                          UintegerValue(100),
                          MakeUintegerAccessor(&SwitchMultiQueuePort::m_maxQueueSize),
                          MakeUintegerChecker<uint32_t>())
            .AddAttribute("Scheduler",
                          "Scheduler instance for queue selection.",
                          PointerValue(),
                          MakePointerAccessor(&SwitchMultiQueuePort::SetScheduler,
                                              &SwitchMultiQueuePort::GetScheduler),
                          MakePointerChecker<SwitchScheduler>());
    return tid;
}

SwitchMultiQueuePort::SwitchMultiQueuePort()
    : m_numQueues(4),
      m_maxQueueSize(100)
{
    NS_LOG_FUNCTION(this);
    SetNumQueues(m_numQueues);
}

SwitchMultiQueuePort::~SwitchMultiQueuePort()
{
    NS_LOG_FUNCTION(this);
}

void
SwitchMultiQueuePort::SetScheduler(Ptr<SwitchScheduler> scheduler)
{
    NS_LOG_FUNCTION(this << scheduler);
    m_scheduler = scheduler;
    if (m_scheduler)
    {
        m_scheduler->SetNumQueues(m_numQueues);
    }
}

Ptr<SwitchScheduler>
SwitchMultiQueuePort::GetScheduler() const
{
    return m_scheduler;
}

void
SwitchMultiQueuePort::SetNumQueues(uint32_t n)
{
    NS_LOG_FUNCTION(this << n);
    m_numQueues = std::max(1u, n);
    m_queues.assign(m_numQueues, std::queue<QueueItem>());
    if (m_scheduler)
    {
        m_scheduler->SetNumQueues(m_numQueues);
    }
}

uint32_t
SwitchMultiQueuePort::GetNumQueues() const
{
    return m_numQueues;
}

bool
SwitchMultiQueuePort::DoEnqueue(const QueueItem& item)
{
    uint32_t q = static_cast<uint32_t>(item.priority);
    if (q >= m_numQueues)
    {
        q = m_numQueues - 1;
    }

    if (m_queues[q].size() >= m_maxQueueSize)
    {
        return false;
    }

    m_queues[q].push(item);
    return true;
}

bool
SwitchMultiQueuePort::Dequeue(QueueItem& item)
{
    if (!HasQueued())
    {
        return false;
    }

    std::vector<uint32_t> sizes(m_numQueues, 0);
    for (uint32_t i = 0; i < m_numQueues; ++i)
    {
        sizes[i] = static_cast<uint32_t>(m_queues[i].size());
    }

    uint32_t chosen = UINT32_MAX;
    if (m_scheduler)
    {
        chosen = m_scheduler->SelectNextQueue(sizes);
    }
    else
    {
        for (uint32_t i = 0; i < m_numQueues; ++i)
        {
            if (sizes[i] > 0)
            {
                chosen = i;
                break;
            }
        }
    }

    if (chosen == UINT32_MAX || m_queues[chosen].empty())
    {
        return false;
    }

    item = m_queues[chosen].front();
    m_queues[chosen].pop();
    return true;
}

bool
SwitchMultiQueuePort::HasQueued() const
{
    for (const auto& q : m_queues)
    {
        if (!q.empty())
        {
            return true;
        }
    }
    return false;
}

} // namespace ns3
