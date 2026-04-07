/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

//
// Unified Ethernet channel for ns-3.
//
// Supports shared-medium half-duplex (hub / 10BASE2 segment) and full-duplex
// point-to-point or switched topologies without code duplication.  The
// distinction is enforced at the device level: a half-duplex device checks
// IsBusy() before transmitting and treats a busy medium as a collision;
// a full-duplex device passes fullDuplex=true to TransmitStart(), which
// bypasses the busy check while still updating the medium state so that
// monitoring and switch-port logic can observe wire activity.
//
// The channel maintains a stable device-ID space: once a device is assigned
// an ID via Attach(), that ID never changes even if the device is temporarily
// detached.  Switch-port models depend on this property.

#ifndef ETHERNET_CHANNEL_H
#define ETHERNET_CHANNEL_H

#include "ns3/channel.h"
#include "ns3/data-rate.h"
#include "ns3/nstime.h"
#include "ns3/ptr.h"

#include <cstdint>
#include <vector>

namespace ns3
{

class EthernetNetDevice;
class Packet;

/**
 * @ingroup ethernet
 * @brief Observable state of the shared Ethernet medium.
 *
 * Half-duplex devices use this to detect carrier before transmitting.
 * Full-duplex devices may query it for diagnostics.
 */
enum class EthernetWireState : uint8_t
{
    IDLE,         ///< No signal on the wire; medium is available.
    TRANSMITTING, ///< A device is serialising bits onto the medium.
    PROPAGATING,  ///< Last bit sent; signal still propagating to receivers.
};

/**
 * @ingroup ethernet
 * @brief Record for one device attached to an EthernetChannel.
 *
 * A device may be logically detached (active == false) without freeing its
 * slot.  The stable index is essential for switch-port modelling where a
 * port goes down and later comes back up.
 */
struct EthernetDeviceRec
{
    Ptr<EthernetNetDevice> device; // Attached net device.
    bool active;                   // Whether the device may send or receive.

    EthernetDeviceRec()
        : active(false)
    {
    }

    explicit EthernetDeviceRec(Ptr<EthernetNetDevice> dev)
        : device(dev),
          active(true)
    {
    }

    bool IsActive() const
    {
        return active;
    }
};

/**
 * @ingroup ethernet
 * @brief One transmission currently owned by the channel.
 *
 * Full-duplex links may carry multiple simultaneous transmissions in
 * opposite directions.  The channel therefore tracks each transmitter
 * independently instead of relying on a single global "current packet".
 */
struct EthernetTransmitRec
{
    Ptr<const Packet> packet; // Packet being serialised or propagated.
    uint32_t srcId;           // Channel-assigned source device ID.

    EthernetTransmitRec(Ptr<const Packet> p, uint32_t id)
        : packet(p),
          srcId(id)
    {
    }
};

/**
 * @ingroup ethernet
 * @brief Ethernet physical medium.
 *
 * Models the wire, patch panel, or backplane interconnect between
 * EthernetNetDevice instances.  The channel is agnostic to line rate;
 * 1 GbE, 10 GbE, and 40 GbE are distinguished solely by the DataRate
 * attribute, which the attached devices read after Attach().
 *
 * # Half-duplex (hub / legacy shared segment)
 * The state machine (IDLE → TRANSMITTING → PROPAGATING → IDLE) serialises
 * medium access.  Devices call IsBusy() to sense carrier before transmitting
 * and detect a collision when TransmitStart() returns false.  CSMA/CD
 * backoff is entirely the responsibility of EthernetNetDevice.
 *
 * # Full-duplex (switch fabric / dedicated patch cable)
 * Devices pass `fullDuplex = true` to TransmitStart(), which bypasses the
 * busy check.  Delivery is broadcast to all other active devices after the
 * propagation delay; MAC-address filtering is the switch's responsibility.
 *
 * # Switch readiness
 * More than two devices may be attached so that a single channel can model
 * a hub segment.  A switch is built by connecting one EthernetChannel per
 * port and implementing forwarding in a separate switch model — not here.
 *
 * Attributes
 * ----------
 * | Name     | Default | Description                         |
 * |----------|---------|-------------------------------------|
 * | DataRate | 1 Gbps  | Line rate advertised to devices     |
 * | Delay    | 0 ns    | One-way propagation delay           |
 */
class EthernetChannel : public Channel
{
  public:
    /**
     * @brief Get the TypeId.
     * @return The object TypeId.
     */
    static TypeId GetTypeId();

    EthernetChannel();
    ~EthernetChannel() override;

    EthernetChannel(const EthernetChannel&) = delete;
    EthernetChannel& operator=(const EthernetChannel&) = delete;

    // Device management

    /**
     * @brief Attach @p device to this channel.
     *
     * The device receives a stable integer ID (its index in the internal
     * list) that persists across Detach() / Reattach() cycles.
     *
     * @return Assigned device ID (non-negative).
     */
    int32_t Attach(Ptr<EthernetNetDevice> device);

    /**
     * @brief Mark @p device inactive without removing its slot.
     * @return true on success; false if not found or already inactive.
     */
    bool Detach(Ptr<EthernetNetDevice> device);

    /**
     * @brief Mark the device at @p deviceId inactive.
     * @return true on success.
     */
    bool Detach(uint32_t deviceId);

    /**
     * @brief Reactivate a previously detached device (by pointer).
     * @return true on success; false if already active or not found.
     */
    bool Reattach(Ptr<EthernetNetDevice> device);

    /**
     * @brief Reactivate the device at @p deviceId.
     * @return true on success.
     */
    bool Reattach(uint32_t deviceId);

    // Transmission control  (called by EthernetNetDevice)

    /**
     * @brief Signal that device @p srcId has begun placing bits on the medium.
     *
     * In half-duplex mode (@p fullDuplex == false) the call fails when the
     * medium is not IDLE, allowing the device to detect carrier-busy or a
     * late collision.
     *
     * In full-duplex mode the call always succeeds for an active device
     * because independent TX/RX paths make collisions impossible.
     *
     * @param p          Packet being transmitted (held by reference until
     *                   PropagationCompleteEvent fires).
     * @param srcId      Channel-assigned ID of the transmitting device.
     * @param fullDuplex Pass true for full-duplex devices.
     * @return true if the channel accepted the request.
     */
    bool TransmitStart(Ptr<const Packet> p, uint32_t srcId, bool fullDuplex = false);

    /**
     * @brief Signal that the last bit has left the source device.
     *
     * Schedules EthernetNetDevice::Receive() on every other active device
     * after the propagation delay, then schedules PropagationCompleteEvent().
     *
     * @param srcId Channel-assigned source device ID.
     * @return true unless the source device was detached during transmission.
     */
    bool TransmitEnd(uint32_t srcId);

    /**
     * @brief Invoked after the propagation delay; returns the medium to IDLE.
     */
    void PropagationCompleteEvent();

    // Queries

    /** @return true when the medium state is not IDLE. */
    bool IsBusy() const;

    /**
     * @param deviceId Index to query.
     * @return true if the slot exists and the device is active.
     */
    bool IsActive(uint32_t deviceId) const;

    EthernetWireState GetState() const;
    DataRate GetDataRate() const;
    Time GetDelay() const;

    /** @return Number of currently active (attached and enabled) devices. */
    uint32_t GetNumActDevices() const;

    // Channel base-class interface
    std::size_t GetNDevices() const override;
    Ptr<NetDevice> GetDevice(std::size_t i) const override;

    /**
     * @brief Typed accessor returning the i-th device as EthernetNetDevice.
     */
    Ptr<EthernetNetDevice> GetEthernetDevice(std::size_t i) const;

    /**
     * @brief Resolve a device pointer to its channel-assigned ID.
     *
     * @return  ≥ 0   Active device ID.
     *           -2   Found but currently inactive.
     *           -1   Not found.
     */
    int32_t GetDeviceNum(Ptr<EthernetNetDevice> device) const;

  private:
    void UpdateState();

    DataRate m_bps; ///< Configured line rate.
    Time m_delay;   ///< One-way propagation delay.

    std::vector<EthernetDeviceRec> m_deviceList;            ///< All records; indices are stable.
    std::vector<EthernetTransmitRec> m_activeTransmissions; ///< Frames currently serialising.
    uint32_t m_activePropagations;                          ///< Signals still in flight.
    EthernetWireState m_state;                              ///< Current medium state.
};

} // namespace ns3

#endif /* ETHERNET_CHANNEL_H */
