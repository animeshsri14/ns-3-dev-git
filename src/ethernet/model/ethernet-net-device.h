/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

/*
 * IEEE 802.3 Ethernet net device for ns-3 (DIX/EtherType only).
 *
 * Supports:
 *   - 1 GbE / 10 GbE / 40 GbE (and any other DataRate from the channel)
 *   - Full-duplex: independent TX/RX paths; no collision possible
 *   - Half-duplex: CSMA/CD with binary exponential backoff (EthernetBackoff)
 *   - Minimum frame padding (IEEE 802.3: 64-byte minimum)
 *   - MTU enforcement on the transmit path
 *   - Per-device TX/RX enable for switch-port down modeling
 *   - SendFrom() support, required for switch frame forwarding
 *
 * TX state machine
 *
 *   Full-duplex:
 *
 *       READY -- Send()--> BUSY --TxComplete--> GAP --IFG--> READY
 *
 *   Half-duplex (adds backoff on carrier-busy or channel rejection):
 *
 *       READY -- Send()--> BUSY --TxComplete--> GAP --IFG--> READY
 *                |  |
 *                |  |-- BACKOFF <--(retry)
 *                |--(max retries)--> abort
 */

#ifndef ETHERNET_NET_DEVICE_H
#define ETHERNET_NET_DEVICE_H

#include "ethernet-backoff.h"

#include "ns3/address.h"
#include "ns3/callback.h"
#include "ns3/data-rate.h"
#include "ns3/error-model.h"
#include "ns3/mac48-address.h"
#include "ns3/net-device.h"
#include "ns3/node.h"
#include "ns3/nstime.h"
#include "ns3/packet.h"
#include "ns3/ptr.h"
#include "ns3/queue-fwd.h"
#include "ns3/traced-callback.h"

namespace ns3
{

class EthernetChannel;

/**
 * @defgroup ethernet Ethernet Network Device
 *
 * IEEE 802.3 Ethernet net device and channel model for ns-3.
 * Supports 1/10/40 GbE and full- or half-duplex operation.
 */

/**
 * @ingroup ethernet
 * @brief IEEE 802.3 Ethernet net device.
 */
class EthernetNetDevice : public NetDevice
{
  public:
    /**
     * @brief Get the TypeId.
     * @return The object TypeId.
     */
    static TypeId GetTypeId();

    /** @brief Duplex operating mode. */
    enum DuplexMode : uint8_t
    {
        FULL_DUPLEX = 0, ///< Independent TX/RX paths; collisions impossible.
        HALF_DUPLEX,     ///< Shared medium; CSMA/CD backoff active.
    };

    EthernetNetDevice();
    ~EthernetNetDevice() override;

    EthernetNetDevice(const EthernetNetDevice&) = delete;
    EthernetNetDevice& operator=(const EthernetNetDevice&) = delete;

    /**
     * @brief Set the IEEE 802.3 interframe gap.
     *
     * The default is 96 bit-times at the channel line rate, calculated
     * automatically in Attach(). Override only if needed.
     */
    void SetInterframeGap(Time t);

    /**
     * @brief Attach the device to an EthernetChannel.
     *
     * Reads DataRate from the channel, computes the IFG and backoff slot
     * time, registers the device with the channel, and raises the link-up
     * event. A transmit queue must be attached before calling this.
     *
     * @return true on success.
     */
    bool Attach(Ptr<EthernetChannel> channel);

    /**
     * @brief Attach a transmit queue.
     *
     * Must be called before Attach(). Typically a DropTailQueue<Packet>.
     */
    void SetQueue(Ptr<Queue<Packet>> queue);

    /** @return Pointer to the transmit queue. */
    Ptr<Queue<Packet>> GetQueue() const;

    /**
     * @brief Attach a receive error model.
     *
     * Each received frame is passed through the model before any other
     * processing. Frames flagged as corrupt are dropped and PhyRxDrop fires.
     */
    void SetReceiveErrorModel(Ptr<ErrorModel> em);

    /**
     * @brief Set the duplex mode.
     *
     * Call before Attach().
     */
    void SetDuplexMode(DuplexMode mode);

    DuplexMode GetDuplexMode() const;

    // Per-path enable / disable  (switch port modeling)

    void SetSendEnable(bool enable);
    bool IsSendEnabled() const;

    void SetReceiveEnable(bool enable);
    bool IsReceiveEnabled() const;

    // Receive path  (called by EthernetChannel via ScheduleWithContext)

    /**
     * @brief Deliver an incoming frame from the channel.
     *
     * @param packet  Frame including Ethernet header and FCS trailer.
     * @param sender  Transmitting device (used for diagnostics and for
     *                loopback filtering in half-duplex mode).
     */
    void Receive(Ptr<const Packet> packet, Ptr<EthernetNetDevice> sender);

    // NetDevice interface

    void SetIfIndex(uint32_t index) override;
    uint32_t GetIfIndex() const override;
    Ptr<Channel> GetChannel() const override;
    bool SetMtu(uint16_t mtu) override;
    uint16_t GetMtu() const override;
    void SetAddress(Address address) override;
    Address GetAddress() const override;
    bool IsLinkUp() const override;
    void AddLinkChangeCallback(Callback<void> cb) override;
    bool IsBroadcast() const override;
    Address GetBroadcast() const override;
    bool IsMulticast() const override;
    Address GetMulticast(Ipv4Address group) const override;
    Address GetMulticast(Ipv6Address addr) const override;
    bool IsPointToPoint() const override;
    bool IsBridge() const override;
    bool Send(Ptr<Packet> packet, const Address& dest, uint16_t protocolNumber) override;
    bool SendFrom(Ptr<Packet> packet,
                  const Address& source,
                  const Address& dest,
                  uint16_t protocolNumber) override;
    Ptr<Node> GetNode() const override;
    void SetNode(Ptr<Node> node) override;
    bool NeedsArp() const override;
    void SetReceiveCallback(NetDevice::ReceiveCallback cb) override;
    void SetPromiscReceiveCallback(NetDevice::PromiscReceiveCallback cb) override;
    bool SupportsSendFrom() const override;

    /**
     * @brief Assign a deterministic stream to the CSMA/CD backoff RNG.
     * @return Number of streams consumed: 1 in half-duplex, 0 in full-duplex.
     */
    int64_t AssignStreams(int64_t stream);

  protected:
    void DoDispose() override;

  private:
    // Frame construction / deconstruction

    /**
     * @brief Prepend Ethernet header, pad to minimum frame size, and append
     *        FCS trailer.
     *
     * The EtherType is set to @p protocolNumber.
     *
     * Padding to the IEEE 802.3 minimum payload (46 bytes) is applied here so
     * that all transmitted frames are at least 64 bytes long.
     */
    void AddHeader(Ptr<Packet> p, Mac48Address source, Mac48Address dest, uint16_t protocolNumber);

    /**
     * @brief Strip Ethernet header and FCS; populate frame metadata.
     *
     * @param[in,out] p        Frame (header/trailer removed in place).
     * @param[out]    src      Source MAC.
     * @param[out]    dst      Destination MAC.
     * @param[out]    protocol EtherType.
     * @return true if the frame was well-formed.
     */
    bool ProcessHeader(Ptr<Packet> p, Mac48Address& src, Mac48Address& dst, uint16_t& protocol);

    // TX state machine

    /** Internal states of the transmit path. */
    enum TxMachineState : uint8_t
    {
        READY,   ///< Idle; ready to accept and begin sending the next frame.
        BUSY,    ///< Serializing bits onto the channel.
        GAP,     ///< Observing the interframe gap.
        BACKOFF, ///< (Half-duplex) waiting out a CSMA/CD backoff interval.
    };

    /**
     * @brief Attempt to begin transmitting m_currentPkt.
     *
     * Half-duplex: checks for carrier; backs off on busy or channel rejection.
     * Full-duplex: calls TransmitStart unconditionally.
     */
    void TransmitStart();

    /**
     * @brief Called when the last bit of m_currentPkt leaves the device.
     *
     * Notifies the channel via TransmitEnd(), transitions BUSY to GAP, and
     * schedules TransmitReadyEvent() after the interframe gap.
     */
    void TransmitCompleteEvent();

    /**
     * @brief Called after the IFG; returns the state machine to READY.
     *
     * Resets the backoff counter on the assumption of a successful prior
     * transmission, then dequeues and begins the next frame if available.
     */
    void TransmitReadyEvent();

    /**
     * @brief Discard m_currentPkt after exhausting CSMA/CD retries.
     *
     * Fires MacTxDrop and PhyTxDrop traces, resets state to GAP, and
     * schedules TransmitReadyEvent().
     */
    void TransmitAbort();

    /** @brief Raise the link-up notification. */
    void NotifyLinkUp();

    // Channel and queuing
    Ptr<EthernetChannel> m_channel;      ///< Attached channel.
    Ptr<Queue<Packet>> m_queue;          ///< Transmit queue.
    Ptr<Packet> m_currentPkt;            ///< Packet being serialized.
    Ptr<ErrorModel> m_receiveErrorModel; ///< Optional RX error injection.

    // TX state
    TxMachineState m_txMachineState; ///< Current TX state.
    uint32_t m_deviceId;             ///< Channel-assigned device ID.

    // Operating modes
    DuplexMode m_duplexMode; ///< FULL_DUPLEX or HALF_DUPLEX.
    bool m_sendEnable;       ///< TX path enabled.
    bool m_receiveEnable;    ///< RX path enabled.

    // Timing
    DataRate m_bps;        ///< Line rate (from channel).
    Time m_tInterframeGap; ///< Duration of one IFG period.
    Time m_slotTime;       ///< 512 bit-times (backoff quantum).

    // CSMA/CD backoff (half-duplex only)
    EthernetBackoff m_backoff; ///< Backoff engine; reset on success.

    // Node / addressing
    Ptr<Node> m_node;
    Mac48Address m_address;
    uint32_t m_ifIndex;
    bool m_linkUp;
    uint32_t m_mtu;

    TracedCallback<> m_linkChangeCallbacks;
    NetDevice::ReceiveCallback m_rxCallback;
    NetDevice::PromiscReceiveCallback m_promiscRxCallback;

    // Trace sources

    TracedCallback<Ptr<const Packet>> m_macTxTrace;          ///< Enqueued for TX.
    TracedCallback<Ptr<const Packet>> m_macTxDropTrace;      ///< Dropped before TX.
    TracedCallback<Ptr<const Packet>> m_macPromiscRxTrace;   ///< Promiscuous RX.
    TracedCallback<Ptr<const Packet>> m_macRxTrace;          ///< Delivered to stack.
    TracedCallback<Ptr<const Packet>> m_macTxBackoffTrace;   ///< CSMA/CD backoff started.
    TracedCallback<Ptr<const Packet>> m_phyTxBeginTrace;     ///< Serialization started.
    TracedCallback<Ptr<const Packet>> m_phyTxEndTrace;       ///< Serialization complete.
    TracedCallback<Ptr<const Packet>> m_phyTxDropTrace;      ///< TX abort drop.
    TracedCallback<Ptr<const Packet>> m_phyRxEndTrace;       ///< Frame received.
    TracedCallback<Ptr<const Packet>> m_phyRxDropTrace;      ///< RX drop (error/disabled).
    TracedCallback<Ptr<const Packet>> m_snifferTrace;        ///< Non-promiscuous sniffer.
    TracedCallback<Ptr<const Packet>> m_promiscSnifferTrace; ///< Promiscuous sniffer.

    // Constants

    static const uint16_t DEFAULT_MTU = 1500;   ///< Standard Ethernet payload MTU.
    static const uint16_t MIN_PAYLOAD_DIX = 46; ///< Min payload bytes (Ethernet II).
};

} // namespace ns3

#endif /* ETHERNET_NET_DEVICE_H */
