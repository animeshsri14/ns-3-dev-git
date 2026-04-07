/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

// Switched Ethernet - SwitchNetDevice
//
// The SwitchNetDevice is a "virtual" aggregating device that owns N
// physical port NetDevices.  It intercepts received frames via
// RegisterProtocolHandler, makes a MAC-learning forwarding decision, and
// dispatches each frame to the appropriate per-port SwitchPortQueueManager.
//
// Architecture overview:
//
//   Node
//     - SwitchNetDevice (aggregator, no channel of its own)
//       - MacLearningTable (MAC -> port-index)
//       - port[0] -> EthernetNetDevice + SwitchPortQueueManager
//       - port[1] -> EthernetNetDevice + SwitchPortQueueManager
//       - port[N-1] -> EthernetNetDevice + SwitchPortQueueManager
//
// The SwitchNetDevice follows the same pattern as BridgeNetDevice but adds:
//   1. Per-port SwitchPortQueueManager with pluggable scheduling.
//   2. Store-and-forward: frames wait for full serialisation before being
//      forwarded (modelled via the TransmitStart latency in the port manager).
//   3. PortState enum on every port (forwarding engine checks it before
//      learning or flooding).
//
// Attributes:
//   - EnableLearning   (bool, default true)
//   - DefaultQueueType (string TypeId, default "ns3::SwitchMultiQueuePort")
//   - Mtu              (uint16_t, default 1500)
//
// Trace sources:
//   - MacLearn    - fires on every new learn event
//   - Flood       - fires when an unknown-destination frame is flooded
//   - PortDrop    - fires when a frame is dropped due to port state / queue

#ifndef SWITCH_NET_DEVICE_H
#define SWITCH_NET_DEVICE_H

#include "mac-learning-table.h"
#include "switch-port-queue-manager.h"

#include "ns3/mac48-address.h"
#include "ns3/net-device.h"
#include "ns3/node.h"
#include "ns3/nstime.h"
#include "ns3/object-factory.h"
#include "ns3/packet.h"
#include "ns3/traced-callback.h"

#include <cstdint>
#include <vector>

namespace ns3
{

/**
 * @ingroup switched-ethernet
 * @brief Per-port record kept by the SwitchNetDevice.
 */
struct SwitchPort
{
    Ptr<NetDevice> device;                    //!< Physical port NetDevice
    Ptr<SwitchPortQueueManager> queueManager; //!< Egress queue + scheduler
    uint32_t portIndex;                       //!< This port's index (0-based)
};

/**
 * @ingroup switched-ethernet
 * @brief Modular Ethernet switch forwarding engine.
 *
 * @see BridgeNetDevice for the simpler (no per-port queuing) predecessor.
 */
class SwitchNetDevice : public NetDevice
{
  public:
    static TypeId GetTypeId();

    SwitchNetDevice();
    ~SwitchNetDevice() override;

    // Delete copy/assignment.
    SwitchNetDevice(const SwitchNetDevice&) = delete;
    SwitchNetDevice& operator=(const SwitchNetDevice&) = delete;

    // Port management

    /**
     * @brief Add a physical port to the switch.
     *
     * Creates a SwitchPortQueueManager (of type DefaultQueueType) for the
     * port, binds it to the device, registers a promiscuous protocol handler
     * so the switch sees all frames arriving on the port, and wires the
     * BridgeChannel.
     *
     * @param device     The physical port NetDevice (e.g., EthernetNetDevice).
     * @param queueMgr   Optional: a pre-configured SwitchPortQueueManager.
     *                   If nullptr, one is created via the DefaultQueueType
     *                   ObjectFactory.
     */
    void AddPort(Ptr<NetDevice> device, Ptr<SwitchPortQueueManager> queueMgr = nullptr);

    /**
     * @brief Get the number of physical ports.
     * @return Port count.
     */
    uint32_t GetNPorts() const;

    /**
     * @brief Get the port record at index @p i.
     * @param i Port index.
     * @return Const reference to the SwitchPort struct.
     */
    const SwitchPort& GetPort(uint32_t i) const;

    /**
     * @brief Replace the queue manager on an existing port.
     *
     * Useful in simulations that want to change scheduling policy mid-run
     * (e.g., to demonstrate the effect of different schedulers).
     * Any packets currently in the old queue manager are dropped.
     *
     * @param portIndex  Port to reconfigure.
     * @param queueMgr   New queue manager.
     */
    void SetPortQueueManager(uint32_t portIndex, Ptr<SwitchPortQueueManager> queueMgr);

    /**
     * @brief Get the queue manager on an existing port.
     *
     * Allows test code and advanced scripts to inspect or reconfigure the
     * per-port queue manager after installation (e.g., to set STP port state).
     *
     * @param portIndex Port index.
     * @return Ptr to the SwitchPortQueueManager, or nullptr if out of range.
     */
    Ptr<SwitchPortQueueManager> GetPortQueueManager(uint32_t portIndex) const;

    // STP PortState helpers (reserved for future STP implementation)

    /**
     * @brief Set the STP state of a port.
     * @param portIndex Port index.
     * @param state     New PortState value.
     */
    void SetPortState(uint32_t portIndex, SwitchPortQueueManager::PortState state);

    /**
     * @brief Get the STP state of a port.
     * @param portIndex Port index.
     * @return Current PortState.
     */
    SwitchPortQueueManager::PortState GetPortState(uint32_t portIndex) const;

    // MAC table management

    /**
     * @brief Flush the MAC learning table.
     */
    void FlushMacTable();

    /**
     * @brief Get a pointer to the MAC learning table.
     * @return Ptr to the MacLearningTable object.
     */
    Ptr<MacLearningTable> GetMacLearningTable() const;

    /**
     * @brief Set the default queue type used when adding ports.
     * @param type TypeId string of the SwitchPortQueueManager subclass.
     */
    void SetDefaultQueueType(const std::string& type);

    /**
     * @brief Get the default queue type used when adding ports.
     * @return TypeId string.
     */
    std::string GetDefaultQueueType() const;

    // NetDevice interface

    void SetIfIndex(const uint32_t index) override;
    uint32_t GetIfIndex() const override;
    Ptr<Channel> GetChannel() const override;
    void SetAddress(Address address) override;
    Address GetAddress() const override;
    bool SetMtu(const uint16_t mtu) override;
    uint16_t GetMtu() const override;
    bool IsLinkUp() const override;
    void AddLinkChangeCallback(Callback<void> callback) override;
    bool IsBroadcast() const override;
    Address GetBroadcast() const override;
    bool IsMulticast() const override;
    Address GetMulticast(Ipv4Address multicastGroup) const override;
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

  protected:
    void DoDispose() override;
    void NotifyLinkChange();

    /**
     * @brief Invoked by the node's protocol handler for every frame arriving
     *        on any of the switch's physical ports.
     *
     * Implements the full MAC learning + forwarding logic:
     *  1. If learning is enabled and the port is in LEARNING or FORWARDING
     *     state, call MacLearningTable::Learn().
     *  2. If dst is broadcast/multicast, call FloodFrame().
     *  3. If dst is known unicast, call ForwardUnicast().
     *  4. If dst is unknown unicast, call FloodFrame().
     *
     * @param ingressDevice  The port the frame arrived on.
     * @param packet         The received Ethernet frame.
     * @param protocol       EtherType.
     * @param src            Source MAC (from Ethernet header).
     * @param dst            Destination MAC (from Ethernet header).
     * @param packetType     Unicast / broadcast / multicast / other-host.
     */
    void ReceiveFromDevice(Ptr<NetDevice> ingressDevice,
                           Ptr<const Packet> packet,
                           uint16_t protocol,
                           const Address& src,
                           const Address& dst,
                           PacketType packetType);

    /**
     * @brief Forward a unicast frame to a single known egress port.
     *
     * @param ingressPort Ingress port index (to avoid hairpin forwarding).
     * @param packet      Frame to forward.
     * @param protocol    EtherType.
     * @param src         Source MAC48.
     * @param dst         Destination MAC48.
     * @param egressPort  Egress port index from MAC table lookup.
     */
    void ForwardUnicast(uint32_t ingressPort,
                        Ptr<const Packet> packet,
                        uint16_t protocol,
                        Mac48Address src,
                        Mac48Address dst,
                        uint32_t egressPort);

    /**
     * @brief Flood a frame out of all ports except the ingress port.
     *
     * Used for broadcast frames, multicast frames, and unknown-unicast
     * frames (when the MAC table has no entry for the destination).
     *
     * @param ingressPort Ingress port index.
     * @param packet      Frame to flood.
     * @param protocol    EtherType.
     * @param src         Source MAC48.
     * @param dst         Destination MAC48.
     */
    void FloodFrame(uint32_t ingressPort,
                    Ptr<const Packet> packet,
                    uint16_t protocol,
                    Mac48Address src,
                    Mac48Address dst);

  private:
    /**
     * @brief Find the port index for a given NetDevice pointer.
     * @param device  Physical port device.
     * @return Port index, or UINT32_MAX if not found.
     */
    uint32_t FindPortIndex(Ptr<NetDevice> device) const;

    /**
     * @brief Extract a packet priority from tags (SocketPriorityTag).
     * @param packet Packet to inspect.
     * @return Priority value, default 0 if none found.
     */
    uint8_t GetPacketPriority(Ptr<const Packet> packet) const;

    std::vector<SwitchPort> m_ports;  //!< All registered ports
    Ptr<MacLearningTable> m_macTable; //!< MAC/port learning table
    Ptr<Channel> m_channel;           //!< Aggregated virtual channel
    Ptr<Node> m_node;                 //!< Owning node
    Mac48Address m_address;           //!< Switch's own MAC address
    uint32_t m_ifIndex;               //!< Interface index
    uint16_t m_mtu;                   //!< MTU
    bool m_enableLearning;            //!< Enable MAC learning

    ObjectFactory m_portQueueFactory; //!< Factory for port queue managers
    std::string m_defaultQueueType;   //!< Default queue manager TypeId

    // Rx callbacks (used when upper layers assign IP to the switch itself,
    // which is uncommon but supported for management traffic).
    TracedCallback<> m_linkChangeCallbacks; //!< Aggregated link-change notifications
    NetDevice::ReceiveCallback m_rxCallback;
    NetDevice::PromiscReceiveCallback m_promiscRxCallback;

    // Trace sources
    TracedCallback<Mac48Address, uint32_t> m_macLearnTrace; //!< MAC learn event
    TracedCallback<Mac48Address> m_floodTrace;              //!< Unknown-unicast flood
    TracedCallback<Ptr<const Packet>> m_portDropTrace;      //!< Port drop event
};

} // namespace ns3

#endif /* SWITCH_NET_DEVICE_H */
