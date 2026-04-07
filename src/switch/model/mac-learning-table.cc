/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "mac-learning-table.h"

#include "ns3/log.h"
#include "ns3/nstime.h"
#include "ns3/simulator.h"
#include "ns3/trace-source-accessor.h"
#include "ns3/uinteger.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("MacLearningTable");

NS_OBJECT_ENSURE_REGISTERED(MacLearningTable);

TypeId
MacLearningTable::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::MacLearningTable")
            .SetParent<Object>()
            .SetGroupName("SwitchedEthernet")
            .AddConstructor<MacLearningTable>()
            .AddAttribute("AgingTimeout",
                          "Time before a learned MAC entry expires (default "
                          "matches IEEE 802.1D).",
                          TimeValue(Seconds(300)),
                          MakeTimeAccessor(&MacLearningTable::m_agingTimeout),
                          MakeTimeChecker())
            .AddAttribute("MaxEntries",
                          "Maximum number of MAC table entries (0 = unlimited).",
                          UintegerValue(4096),
                          MakeUintegerAccessor(&MacLearningTable::m_maxEntries),
                          MakeUintegerChecker<uint32_t>())
            .AddTraceSource("Learn",
                            "Fired when a new MAC/port entry is added to the table.",
                            MakeTraceSourceAccessor(&MacLearningTable::m_learnTrace),
                            "ns3::MacLearningTable::LearnTracedCallback")
            .AddTraceSource("Expire",
                            "Fired when an entry ages out of the MAC table.",
                            MakeTraceSourceAccessor(&MacLearningTable::m_expireTrace),
                            "ns3::MacLearningTable::ExpireTracedCallback")
            .AddTraceSource("Evict",
                            "Fired when an entry is evicted due to table overflow.",
                            MakeTraceSourceAccessor(&MacLearningTable::m_evictTrace),
                            "ns3::MacLearningTable::EvictTracedCallback");
    return tid;
}

MacLearningTable::MacLearningTable()
    : m_agingTimeout(Seconds(300)),
      m_maxEntries(4096)
{
    NS_LOG_FUNCTION(this);
}

MacLearningTable::~MacLearningTable()
{
    NS_LOG_FUNCTION(this);
}

void
MacLearningTable::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_table.clear();
    Object::DoDispose();
}

void
MacLearningTable::Learn(Mac48Address src, uint32_t portIndex)
{
    NS_LOG_FUNCTION(this << src << portIndex);

    PruneExpired();

    TableKey key = src;
    Time expiry = Simulator::Now() + m_agingTimeout;

    auto it = m_table.find(key);
    if (it != m_table.end())
    {
        // Refresh existing entry.
        if (it->second.portIndex != portIndex)
        {
            NS_LOG_INFO("MAC move: " << src << " from port " << it->second.portIndex << " to port "
                                     << portIndex);
        }
        it->second.portIndex = portIndex;
        it->second.expirationTime = expiry;
        return;
    }

    // New entry: evict oldest if at capacity.
    if (m_maxEntries > 0 && m_table.size() >= m_maxEntries)
    {
        EvictOldest();
    }

    MacTableEntry entry;
    entry.portIndex = portIndex;
    entry.expirationTime = expiry;
    m_table.emplace(key, entry);

    NS_LOG_INFO("Learned MAC " << src << " on port " << portIndex);
    m_learnTrace(src, portIndex);
}

bool
MacLearningTable::Lookup(Mac48Address dst, uint32_t& portIndex)
{
    NS_LOG_FUNCTION(this << dst);

    PruneExpired();

    TableKey key = dst;
    auto it = m_table.find(key);
    if (it == m_table.end())
    {
        NS_LOG_LOGIC("MAC lookup miss: " << dst);
        return false;
    }

    portIndex = it->second.portIndex;
    NS_LOG_LOGIC("MAC lookup hit: " << dst << " -> port " << portIndex);
    return true;
}

void
MacLearningTable::FlushAll()
{
    NS_LOG_FUNCTION(this);
    m_table.clear();
}

uint32_t
MacLearningTable::GetSize() const
{
    return static_cast<uint32_t>(m_table.size());
}

void
MacLearningTable::SetAgingTimeout(Time timeout)
{
    NS_LOG_FUNCTION(this << timeout);
    m_agingTimeout = timeout;
}

Time
MacLearningTable::GetAgingTimeout() const
{
    return m_agingTimeout;
}

void
MacLearningTable::PruneExpired()
{
    Time now = Simulator::Now();
    for (auto it = m_table.begin(); it != m_table.end();)
    {
        if (it->second.expirationTime <= now)
        {
            NS_LOG_INFO("Aging out MAC " << it->first);
            m_expireTrace(it->first);
            it = m_table.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void
MacLearningTable::EvictOldest()
{
    if (m_table.empty())
    {
        return;
    }

    // Find entry with earliest expiration (= learned longest ago).
    auto oldest = m_table.begin();
    for (auto it = m_table.begin(); it != m_table.end(); ++it)
    {
        if (it->second.expirationTime < oldest->second.expirationTime)
        {
            oldest = it;
        }
    }

    NS_LOG_WARN("MAC table full -- evicting " << oldest->first);
    m_evictTrace(oldest->first);
    m_table.erase(oldest);
}

} // namespace ns3
