/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

// Switched Ethernet -- MAC learning table
//
// The table is keyed on Mac48Address alone.  If VLAN-aware learning
// is needed in the future, the key can be extended to
// std::pair<uint16_t, Mac48Address> to partition the table by VLAN ID.

#ifndef MAC_LEARNING_TABLE_H
#define MAC_LEARNING_TABLE_H

#include "ns3/mac48-address.h"
#include "ns3/nstime.h"
#include "ns3/object.h"
#include "ns3/simulator.h"
#include "ns3/traced-callback.h"

#include <cstdint>
#include <map>

namespace ns3
{

/**
 * @ingroup switched-ethernet
 * @brief Per-entry record in the MAC learning table.
 */
struct MacTableEntry
{
    uint32_t portIndex;  //!< Egress port index (0-based).
    Time expirationTime; //!< Absolute simulator time at which this entry ages out.
};

/**
 * @ingroup switched-ethernet
 * @brief MAC/port learning table.
 *
 * Entries are indexed by Mac48Address.  Each entry records the
 * egress port on which a given source MAC was last seen.
 *
 * Attributes:
 *  - AgingTimeout (Time, default 300 s): time before an unrefreshed
 *    entry is removed.
 *  - MaxEntries   (uint32_t, default 4096): safety cap; oldest entry
 *    is evicted if the table is full.
 *
 * Trace sources:
 *  - Learn  -- fired when a new entry is added.
 *  - Expire -- fired when an entry ages out.
 *  - Evict  -- fired when an entry is evicted due to table overflow.
 */
class MacLearningTable : public Object
{
  public:
    /**
     * @brief Key type: MAC address.
     */
    using TableKey = Mac48Address;

    static TypeId GetTypeId();

    MacLearningTable();
    ~MacLearningTable() override;

    /**
     * @brief Record that @p src was seen arriving on @p portIndex.
     *
     * If the entry already exists its expiration time is refreshed.
     * If the entry does not exist it is created (up to MaxEntries; the
     * oldest entry is evicted if the table is full).
     *
     * @param src      Source MAC address.
     * @param portIndex Ingress port index.
     */
    void Learn(Mac48Address src, uint32_t portIndex);

    /**
     * @brief Look up the egress port for a destination address.
     *
     * Returns false if the entry does not exist or has expired.
     * Expired entries are pruned lazily on lookup.
     *
     * @param dst       Destination MAC address.
     * @param portIndex Output: egress port index if found.
     * @return          True if a valid (non-expired) entry was found.
     */
    bool Lookup(Mac48Address dst, uint32_t& portIndex);

    /**
     * @brief Remove all entries in the table.
     */
    void FlushAll();

    /**
     * @brief Return the number of currently active (non-expired) entries.
     * @return Entry count.
     */
    uint32_t GetSize() const;

    /**
     * @brief Set the aging timeout for new entries.
     * @param timeout Aging time.
     */
    void SetAgingTimeout(Time timeout);

    /**
     * @brief Get the current aging timeout.
     * @return Aging time.
     */
    Time GetAgingTimeout() const;

  protected:
    void DoDispose() override;

  private:
    /**
     * @brief Remove entries whose expiration time has passed.
     *
     * Called lazily before every Lookup() to avoid a separate timer.
     */
    void PruneExpired();

    /**
     * @brief Evict the entry with the earliest expiration time.
     *
     * Invoked when the table is full and a new entry must be inserted.
     */
    void EvictOldest();

    std::map<TableKey, MacTableEntry> m_table; //!< The learning table
    Time m_agingTimeout;                       //!< Per-entry aging timeout
    uint32_t m_maxEntries;                     //!< Maximum table size

    // Trace sources
    TracedCallback<Mac48Address, uint32_t> m_learnTrace; //!< Fired on new Learn
    TracedCallback<Mac48Address> m_expireTrace;          //!< Fired on age-out
    TracedCallback<Mac48Address> m_evictTrace;           //!< Fired on eviction
};

} // namespace ns3

#endif /* MAC_LEARNING_TABLE_H */
