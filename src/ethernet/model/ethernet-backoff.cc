/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "ethernet-backoff.h"

#include "ns3/log.h"

#include <algorithm>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("EthernetBackoff");

EthernetBackoff::EthernetBackoff()
    : m_slotTime(NanoSeconds(0)),
      m_numRetries(0),
      m_rng(CreateObject<UniformRandomVariable>())
{
    NS_LOG_FUNCTION(this);
}

EthernetBackoff::~EthernetBackoff()
{
    NS_LOG_FUNCTION(this);
}

void
EthernetBackoff::SetSlotTime(Time slotTime)
{
    NS_LOG_FUNCTION(this << slotTime);
    m_slotTime = slotTime;
}

Time
EthernetBackoff::GetBackoffTime()
{
    NS_LOG_FUNCTION(this);
    NS_ASSERT_MSG(m_slotTime.IsStrictlyPositive(),
                  "EthernetBackoff::GetBackoffTime(): slot time not set. "
                  "Call SetSlotTime() from EthernetNetDevice::Attach().");

    uint32_t k = std::min(m_numRetries, CEILING);
    uint32_t maxSlots = (1u << k) - 1;
    uint32_t slots = (maxSlots == 0) ? 0 : m_rng->GetInteger(0, maxSlots);
    return m_slotTime * slots;
}

void
EthernetBackoff::IncrNumRetries()
{
    ++m_numRetries;
}

void
EthernetBackoff::ResetBackoffTime()
{
    m_numRetries = 0;
}

bool
EthernetBackoff::MaxRetriesReached() const
{
    return m_numRetries >= MAX_RETRIES;
}

int64_t
EthernetBackoff::AssignStreams(int64_t stream)
{
    m_rng->SetStream(stream);
    return 1;
}

} // namespace ns3
