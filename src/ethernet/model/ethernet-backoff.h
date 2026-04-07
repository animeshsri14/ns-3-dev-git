/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

// Ethernet CSMA/CD backoff helper.
//
// This is a plain C++ class (not ns3::Object).  It has no independent
// lifetime, no attributes, and no trace sources.  It is owned as a
// member of EthernetNetDevice.
//
#ifndef ETHERNET_BACKOFF_H
#define ETHERNET_BACKOFF_H

#include "ns3/nstime.h"
#include "ns3/ptr.h"
#include "ns3/random-variable-stream.h"

#include <cstdint>

namespace ns3
{

/**
 * @ingroup ethernet
 * @brief Truncated binary exponential backoff for half-duplex Ethernet.
 *
 * Implements IEEE 802.3 clause 4.2.3.2.5.  After the n-th collision,
 * draw r uniformly from [0, 2^min(n, CEILING) - 1] and wait r
 * slot-times.  The exponent is computed with integer bit-shifting,
 * not floating-point std::pow, to avoid precision issues at large n.
 */
class EthernetBackoff
{
  public:
    EthernetBackoff();
    ~EthernetBackoff();

    /**
     * @brief Set the backoff slot time (one slot = 512 bit-times).
     * @param slotTime Slot duration.
     */
    void SetSlotTime(Time slotTime);

    /**
     * @brief Get a random backoff delay based on the current retry count.
     * @return Backoff duration.
     */
    Time GetBackoffTime();

    /**
     * @brief Increment the retry counter.
     */
    void IncrNumRetries();

    /**
     * @brief Reset the retry counter to zero.
     */
    void ResetBackoffTime();

    /**
     * @brief Check whether the maximum retry count has been reached.
     * @return True if max retries reached.
     */
    bool MaxRetriesReached() const;

    /**
     * @brief Assign a deterministic stream to the RNG.
     * @param stream Stream index to use.
     * @return Number of streams consumed (always 1).
     */
    int64_t AssignStreams(int64_t stream);

  private:
    Time m_slotTime;                  ///< Backoff quantum (512 bit-times).
    uint32_t m_numRetries;            ///< Current retry count.
    Ptr<UniformRandomVariable> m_rng; ///< Random variable for slot draw.

    static constexpr uint32_t MAX_RETRIES = 16; ///< IEEE 802.3 max retries.
    static constexpr uint32_t CEILING = 10;     ///< Exponent cap (window cap = 1023).
};

} // namespace ns3

#endif /* ETHERNET_BACKOFF_H */
