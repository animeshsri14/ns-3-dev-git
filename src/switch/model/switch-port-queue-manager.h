/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

// Switch port queue managers.

#ifndef SWITCH_PORT_QUEUE_MANAGER_H
#define SWITCH_PORT_QUEUE_MANAGER_H

#include "switch-scheduler.h"

#include "ns3/event-id.h"
#include "ns3/mac48-address.h"
#include "ns3/net-device.h"
#include "ns3/nstime.h"
#include "ns3/object.h"
#include "ns3/packet.h"
#include "ns3/ptr.h"

#include <cstdint>
#include <queue>
#include <vector>

namespace ns3
{

/**
 * @ingroup switched-ethernet
 * @brief Base class for switch port queue management.
 */
class SwitchPortQueueManager : public Object
{
  public:
    /**
     * @brief Port spanning-tree style state.
     */
    enum PortState : uint8_t
    {
        PORT_DISABLED = 0,
        PORT_BLOCKING,
        PORT_LISTENING,
        PORT_LEARNING,
        PORT_FORWARDING,
    };

    static TypeId GetTypeId();

    SwitchPortQueueManager();
    ~SwitchPortQueueManager() override;

    /**
     * @brief Attach this queue manager to a NetDevice.
     * @param device Egress NetDevice.
     */
    void SetDevice(Ptr<NetDevice> device);

    /** @return The attached NetDevice. */
    Ptr<NetDevice> GetDevice() const;

    /**
     * @brief Enqueue a frame for egress.
     * @return true if accepted, false if dropped.
     */
    bool Enqueue(Ptr<const Packet> packet,
                 Mac48Address src,
                 Mac48Address dst,
                 uint16_t protocol,
                 uint8_t priority);

    /**
     * @brief Set the port state.
     */
    void SetPortState(PortState state);

    /** @return Current port state. */
    PortState GetPortState() const;

    /** @return True if learning is allowed in the current state. */
    bool IsLearning() const;

    /** @return True if forwarding is allowed in the current state. */
    bool IsForwarding() const;

  protected:
    struct QueueItem
    {
        Ptr<Packet> packet;
        Mac48Address src;
        Mac48Address dst;
        uint16_t protocol;
        uint8_t priority;
    };

    void DoDispose() override;

    virtual bool DoEnqueue(const QueueItem& item) = 0;
    virtual bool Dequeue(QueueItem& item) = 0;
    virtual bool HasQueued() const = 0;

    Time GetSerializationDelay(uint32_t bytes) const;
    void ScheduleDequeue();
    void DequeueEvent();

    Ptr<NetDevice> m_device;
    PortState m_state;
    bool m_busy;
    EventId m_dequeueEvent;
};

/**
 * @ingroup switched-ethernet
 * @brief Single FIFO queue per port (drop-tail).
 */
class SwitchSingleQueuePort : public SwitchPortQueueManager
{
  public:
    static TypeId GetTypeId();

    SwitchSingleQueuePort();
    ~SwitchSingleQueuePort() override;

    void SetMaxQueueSize(uint32_t size);
    uint32_t GetMaxQueueSize() const;

  private:
    bool DoEnqueue(const QueueItem& item) override;
    bool Dequeue(QueueItem& item) override;
    bool HasQueued() const override;

    std::queue<QueueItem> m_queue;
    uint32_t m_maxQueueSize;
};

/**
 * @ingroup switched-ethernet
 * @brief Multi-queue port with pluggable scheduler.
 */
class SwitchMultiQueuePort : public SwitchPortQueueManager
{
  public:
    static TypeId GetTypeId();

    SwitchMultiQueuePort();
    ~SwitchMultiQueuePort() override;

    void SetScheduler(Ptr<SwitchScheduler> scheduler);
    Ptr<SwitchScheduler> GetScheduler() const;

    void SetNumQueues(uint32_t n);
    uint32_t GetNumQueues() const;

  private:
    bool DoEnqueue(const QueueItem& item) override;
    bool Dequeue(QueueItem& item) override;
    bool HasQueued() const override;

    std::vector<std::queue<QueueItem>> m_queues;
    uint32_t m_numQueues;
    uint32_t m_maxQueueSize;
    Ptr<SwitchScheduler> m_scheduler;
};

} // namespace ns3

#endif /* SWITCH_PORT_QUEUE_MANAGER_H */
