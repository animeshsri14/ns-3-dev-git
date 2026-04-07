/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "switch-scheduler.h"

#include "ns3/log.h"
#include "ns3/string.h"
#include "ns3/uinteger.h"

#include <algorithm>
#include <sstream>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("SwitchScheduler");
NS_OBJECT_ENSURE_REGISTERED(SwitchScheduler);
NS_OBJECT_ENSURE_REGISTERED(WrrScheduler);

TypeId
SwitchScheduler::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::SwitchScheduler").SetParent<Object>().SetGroupName("SwitchedEthernet");
    return tid;
}

SwitchScheduler::SwitchScheduler()
    : m_numQueues(0)
{
    NS_LOG_FUNCTION(this);
}

SwitchScheduler::~SwitchScheduler()
{
    NS_LOG_FUNCTION(this);
}

void
SwitchScheduler::SetNumQueues(uint32_t n)
{
    m_numQueues = n;
}

TypeId
WrrScheduler::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::WrrScheduler")
            .SetParent<SwitchScheduler>()
            .SetGroupName("SwitchedEthernet")
            .AddConstructor<WrrScheduler>()
            .AddAttribute("NumQueues",
                          "Number of queues to schedule.",
                          UintegerValue(4),
                          MakeUintegerAccessor(&WrrScheduler::SetNumQueues),
                          MakeUintegerChecker<uint32_t>())
            .AddAttribute("Weights",
                          "Space-separated WRR weights.",
                          StringValue("1 1 1 1"),
                          MakeStringAccessor(&WrrScheduler::SetWeights, &WrrScheduler::GetWeights),
                          MakeStringChecker());
    return tid;
}

WrrScheduler::WrrScheduler()
    : m_current(0),
      m_quotaRemaining(0)
{
    NS_LOG_FUNCTION(this);
    ParseWeightsString("1 1 1 1");
}

WrrScheduler::~WrrScheduler()
{
    NS_LOG_FUNCTION(this);
}

void
WrrScheduler::SetNumQueues(uint32_t n)
{
    SwitchScheduler::SetNumQueues(n);
    NormalizeWeights(n);
    m_current = 0;
    m_quotaRemaining = GetWeight(0);
}

uint32_t
WrrScheduler::SelectNextQueue(const std::vector<uint32_t>& queueSizes)
{
    if (queueSizes.empty())
    {
        return UINT32_MAX;
    }

    const uint32_t n = static_cast<uint32_t>(queueSizes.size());
    if (m_numQueues != n)
    {
        SetNumQueues(n);
    }

    for (uint32_t attempts = 0; attempts < n; ++attempts)
    {
        if (m_quotaRemaining == 0)
        {
            m_current = (m_current + 1) % n;
            m_quotaRemaining = GetWeight(m_current);
        }

        if (queueSizes[m_current] > 0)
        {
            --m_quotaRemaining;
            return m_current;
        }

        m_quotaRemaining = 0;
    }

    return UINT32_MAX;
}

void
WrrScheduler::SetWeights(const std::string& text)
{
    ParseWeightsString(text);
    m_quotaRemaining = GetWeight(m_current);
}

std::string
WrrScheduler::GetWeights() const
{
    std::ostringstream oss;
    for (uint32_t i = 0; i < m_weights.size(); ++i)
    {
        if (i > 0)
        {
            oss << " ";
        }
        oss << m_weights[i];
    }
    return oss.str();
}

void
WrrScheduler::ParseWeightsString(const std::string& text)
{
    std::istringstream iss(text);
    std::vector<uint32_t> weights;
    uint32_t value = 0;
    while (iss >> value)
    {
        weights.push_back(value);
    }
    if (weights.empty())
    {
        weights.assign(1, 1);
    }
    m_weights = weights;
    NormalizeWeights(m_numQueues == 0 ? static_cast<uint32_t>(m_weights.size()) : m_numQueues);
}

void
WrrScheduler::NormalizeWeights(uint32_t n)
{
    if (n == 0)
    {
        return;
    }

    if (m_weights.size() != n)
    {
        std::vector<uint32_t> normalized(n, 1);
        for (uint32_t i = 0; i < std::min(n, static_cast<uint32_t>(m_weights.size())); ++i)
        {
            normalized[i] = std::max(1u, m_weights[i]);
        }
        m_weights.swap(normalized);
    }

    for (auto& w : m_weights)
    {
        w = std::max(1u, w);
    }
}

uint32_t
WrrScheduler::GetWeight(uint32_t index) const
{
    if (m_weights.empty() || index >= m_weights.size())
    {
        return 1;
    }
    return std::max(1u, m_weights[index]);
}

} // namespace ns3
