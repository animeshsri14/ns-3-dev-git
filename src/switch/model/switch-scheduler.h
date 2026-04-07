/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */


#ifndef SWITCH_SCHEDULER_H
#define SWITCH_SCHEDULER_H

#include "ns3/object.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ns3
{

/**
 * @ingroup switched-ethernet
 * @brief Base class for switch port schedulers.
 */
class SwitchScheduler : public Object
{
  public:
    static TypeId GetTypeId();

    SwitchScheduler();
    ~SwitchScheduler() override;

    /**
     * @brief Set the number of queues served by the scheduler.
     * @param n Number of queues.
     */
    virtual void SetNumQueues(uint32_t n);

    /**
     * @brief Select the next queue to serve.
     * @param queueSizes Current sizes of each queue.
     * @return Queue index, or UINT32_MAX if no queue should be served.
     */
    virtual uint32_t SelectNextQueue(const std::vector<uint32_t>& queueSizes) = 0;

  protected:
    uint32_t m_numQueues;
};

/**
 * @ingroup switched-ethernet
 * @brief Weighted round-robin scheduler.
 */
class WrrScheduler : public SwitchScheduler
{
  public:
    static TypeId GetTypeId();

    WrrScheduler();
    ~WrrScheduler() override;

    void SetNumQueues(uint32_t n) override;
    uint32_t SelectNextQueue(const std::vector<uint32_t>& queueSizes) override;

    void SetWeights(const std::string& text);
    std::string GetWeights() const;

  private:
    void ParseWeightsString(const std::string& text);
    void NormalizeWeights(uint32_t n);
    uint32_t GetWeight(uint32_t index) const;

    std::vector<uint32_t> m_weights;
    uint32_t m_current;
    uint32_t m_quotaRemaining;
};

} // namespace ns3

#endif /* SWITCH_SCHEDULER_H */
