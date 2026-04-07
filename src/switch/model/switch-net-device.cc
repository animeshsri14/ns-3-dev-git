/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "switch-net-device.h"

#include "ns3/boolean.h"
#include "ns3/bridge-channel.h"
#include "ns3/channel.h"
#include "ns3/log.h"
#include "ns3/node.h"
#include "ns3/packet.h"
#include "ns3/pointer.h"
#include "ns3/simulator.h"
#include "ns3/socket.h"
#include "ns3/string.h"
#include "ns3/trace-source-accessor.h"
#include "ns3/uinteger.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("SwitchNetDevice");

NS_OBJECT_ENSURE_REGISTERED(SwitchNetDevice);

TypeId
SwitchNetDevice::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::SwitchNetDevice")
            .SetParent<NetDevice>()
            .SetGroupName("SwitchedEthernet")
            .AddConstructor<SwitchNetDevice>()
            .AddAttribute("Mtu",
                          "The MAC-level Maximum Transmission Unit.",
                          UintegerValue(1500),
                          MakeUintegerAccessor(&SwitchNetDevice::SetMtu, &SwitchNetDevice::GetMtu),
                          MakeUintegerChecker<uint16_t>())
            .AddAttribute("EnableLearning",
                          "Enable the MAC address learning algorithm.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&SwitchNetDevice::m_enableLearning),
                          MakeBooleanChecker())
            .AddAttribute("DefaultQueueType",
                          "TypeId of SwitchPortQueueManager to create for each new port "
                          "(e.g., \"ns3::SwitchSingleQueuePort\" for FIFO or "
                          "\"ns3::SwitchMultiQueuePort\" for scheduled multi-queue).",
                          StringValue("ns3::SwitchMultiQueuePort"),
                          MakeStringAccessor(&SwitchNetDevice::SetDefaultQueueType,
                                             &SwitchNetDevice::GetDefaultQueueType),
                          MakeStringChecker())
            // -- Trace sources ----------------------------------------------
            .AddTraceSource("MacLearn",
                            "Fired when a new MAC address is learned. "
                            "Arguments: Mac48Address, port-index.",
                            MakeTraceSourceAccessor(&SwitchNetDevice::m_macLearnTrace),
                            "ns3::SwitchNetDevice::MacLearnTracedCallback")
            .AddTraceSource("Flood",
                            "Fired when a frame is flooded (unknown unicast / broadcast). "
                            "Argument: destination Mac48Address.",
                            MakeTraceSourceAccessor(&SwitchNetDevice::m_floodTrace),
                            "ns3::SwitchNetDevice::FloodTracedCallback")
            .AddTraceSource("PortDrop",
                            "Fired when a frame is dropped due to port state or queue "
                            "overflow.",
                            MakeTraceSourceAccessor(&SwitchNetDevice::m_portDropTrace),
                            "ns3::Packet::TracedCallback");
    return tid;
}

SwitchNetDevice::SwitchNetDevice()
    : m_node(nullptr),
      m_ifIndex(0),
      m_mtu(1500),
      m_enableLearning(true),
      m_defaultQueueType("ns3::SwitchMultiQueuePort")
{
    NS_LOG_FUNCTION(this);
    m_macTable = CreateObject<MacLearningTable>();
    m_portQueueFactory.SetTypeId(m_defaultQueueType);

    // Aggregated virtual channel: collects the physical channels of all ports.
    m_channel = CreateObject<BridgeChannel>();
}

SwitchNetDevice::~SwitchNetDevice()
{
    NS_LOG_FUNCTION(this);
}

void
SwitchNetDevice::DoDispose()
{
    NS_LOG_FUNCTION(this);
    for (auto& port : m_ports)
    {
        port.device = nullptr;
        port.queueManager = nullptr;
    }
    m_ports.clear();
    m_macTable = nullptr;
    m_channel = nullptr;
    m_node = nullptr;
    NetDevice::DoDispose();
}

// Port management
void
SwitchNetDevice::AddPort(Ptr<NetDevice> device, Ptr<SwitchPortQueueManager> queueMgr)
{
    NS_LOG_FUNCTION(this << device);
    NS_ASSERT_MSG(device, "Port device must not be null.");
    NS_ASSERT_MSG(device != this, "Cannot add the switch itself as a port.");
    NS_ASSERT_MSG(m_node, "SwitchNetDevice must belong to a node before ports are added.");
    NS_ASSERT_MSG(device->GetNode() == m_node,
                  "Switch port devices must belong to the same node as the switch.");

    if (!Mac48Address::IsMatchingType(device->GetAddress()))
    {
        NS_FATAL_ERROR("SwitchNetDevice::AddPort(): device does not use EUI-48 addresses.");
    }
    if (!device->SupportsSendFrom())
    {
        NS_FATAL_ERROR("SwitchNetDevice::AddPort(): device does not support SendFrom().");
    }

    // Assign the switch's own address from the first port (matches 802.1D).
    if (m_address == Mac48Address())
    {
        m_address = Mac48Address::ConvertFrom(device->GetAddress());
    }

    // Create a queue manager if none was provided.
    if (!queueMgr)
    {
        queueMgr = m_portQueueFactory.Create<SwitchPortQueueManager>();
    }
    queueMgr->SetDevice(device);

    uint32_t portIdx = static_cast<uint32_t>(m_ports.size());

    SwitchPort port;
    port.device = device;
    port.queueManager = queueMgr;
    port.portIndex = portIdx;
    m_ports.push_back(port);

    // Register promiscuous protocol handler so the switch sees every frame.
    NS_LOG_DEBUG("Registering protocol handler for port "
                 << portIdx << " (" << device->GetInstanceTypeId().GetName() << ")");
    m_node->RegisterProtocolHandler(MakeCallback(&SwitchNetDevice::ReceiveFromDevice, this),
                                    0, // all protocols
                                    device,
                                    true); // promiscuous = true

    device->AddLinkChangeCallback(MakeCallback(&SwitchNetDevice::NotifyLinkChange, this));

    // Register this port's physical channel with the aggregated BridgeChannel
    // so that GetChannel() returns a valid object listing all physical links.
    if (device->GetChannel())
    {
        DynamicCast<BridgeChannel>(m_channel)->AddChannel(device->GetChannel());
    }
}

uint32_t
SwitchNetDevice::GetNPorts() const
{
    return static_cast<uint32_t>(m_ports.size());
}

const SwitchPort&
SwitchNetDevice::GetPort(uint32_t i) const
{
    NS_ASSERT_MSG(i < m_ports.size(), "Port index out of range.");
    return m_ports[i];
}

void
SwitchNetDevice::SetPortQueueManager(uint32_t portIndex, Ptr<SwitchPortQueueManager> queueMgr)
{
    NS_LOG_FUNCTION(this << portIndex);
    NS_ASSERT_MSG(portIndex < m_ports.size(), "Port index out of range.");
    NS_ASSERT_MSG(queueMgr, "Queue manager must not be null.");

    queueMgr->SetDevice(m_ports[portIndex].device);
    m_ports[portIndex].queueManager = queueMgr;

    NS_LOG_INFO("Port " << portIndex << " queue manager replaced with "
                        << queueMgr->GetInstanceTypeId().GetName());
}

Ptr<SwitchPortQueueManager>
SwitchNetDevice::GetPortQueueManager(uint32_t portIndex) const
{
    NS_LOG_FUNCTION(this << portIndex);
    if (portIndex >= m_ports.size())
    {
        NS_LOG_WARN("GetPortQueueManager(): portIndex " << portIndex << " out of range (have "
                                                        << m_ports.size() << " ports).");
        return nullptr;
    }
    return m_ports[portIndex].queueManager;
}

// STP port state
void
SwitchNetDevice::SetPortState(uint32_t portIndex, SwitchPortQueueManager::PortState state)
{
    NS_LOG_FUNCTION(this << portIndex << static_cast<int>(state));
    NS_ASSERT_MSG(portIndex < m_ports.size(), "Port index out of range.");
    m_ports[portIndex].queueManager->SetPortState(state);
}

SwitchPortQueueManager::PortState
SwitchNetDevice::GetPortState(uint32_t portIndex) const
{
    NS_ASSERT_MSG(portIndex < m_ports.size(), "Port index out of range.");
    return m_ports[portIndex].queueManager->GetPortState();
}

// MAC table
void
SwitchNetDevice::FlushMacTable()
{
    NS_LOG_FUNCTION(this);
    m_macTable->FlushAll();
}

Ptr<MacLearningTable>
SwitchNetDevice::GetMacLearningTable() const
{
    return m_macTable;
}

void
SwitchNetDevice::SetDefaultQueueType(const std::string& type)
{
    NS_LOG_FUNCTION(this << type);
    m_defaultQueueType = type;
    m_portQueueFactory.SetTypeId(type);
}

std::string
SwitchNetDevice::GetDefaultQueueType() const
{
    return m_defaultQueueType;
}

// Forwarding engine
void
SwitchNetDevice::ReceiveFromDevice(Ptr<NetDevice> ingressDevice,
                                   Ptr<const Packet> packet,
                                   uint16_t protocol,
                                   const Address& src,
                                   const Address& dst,
                                   PacketType packetType)
{
    NS_LOG_FUNCTION(this << ingressDevice << packet << protocol << src << dst);

    Mac48Address src48 = Mac48Address::ConvertFrom(src);
    Mac48Address dst48 = Mac48Address::ConvertFrom(dst);

    uint32_t ingressPort = FindPortIndex(ingressDevice);
    if (ingressPort == UINT32_MAX)
    {
        NS_LOG_WARN("ReceiveFromDevice: unknown ingress device - dropping.");
        return;
    }

    // Promiscuous callback for upper layers (e.g., pcap sniffer).
    if (!m_promiscRxCallback.IsNull())
    {
        m_promiscRxCallback(this, packet, protocol, src, dst, packetType);
    }

    // Learning
    auto& port = m_ports[ingressPort];
    if (m_enableLearning && port.queueManager->IsLearning())
    {
        // Do not learn broadcast/multicast source addresses.
        if (!src48.IsGroup())
        {
            m_macTable->Learn(src48, ingressPort);
            m_macLearnTrace(src48, ingressPort);
        }
    }

    if (dst48 == m_address)
    {
        if (!m_rxCallback.IsNull())
        {
            m_rxCallback(this, packet, protocol, src);
        }
        return;
    }

    if (!port.queueManager->IsForwarding())
    {
        NS_LOG_LOGIC("Ingress port " << ingressPort
                                     << " is not forwarding; frame consumed after learning.");
        m_portDropTrace(packet);
        return;
    }

    if (dst48.IsBroadcast() || dst48.IsGroup())
    {
        FloodFrame(ingressPort, packet, protocol, src48, dst48);
        return;
    }

    uint32_t egressPort = UINT32_MAX;
    if (m_macTable->Lookup(dst48, egressPort))
    {
        if (egressPort == ingressPort)
        {
            NS_LOG_LOGIC("Destination learned on ingress port " << ingressPort
                                                                << "; dropping hairpin frame.");
            return;
        }

        ForwardUnicast(ingressPort, packet, protocol, src48, dst48, egressPort);
        return;
    }

    FloodFrame(ingressPort, packet, protocol, src48, dst48);
}

void
SwitchNetDevice::ForwardUnicast(uint32_t ingressPort,
                                Ptr<const Packet> packet,
                                uint16_t protocol,
                                Mac48Address src,
                                Mac48Address dst,
                                uint32_t egressPort)
{
    NS_LOG_FUNCTION(this << ingressPort << src << dst << egressPort);

    auto& port = m_ports[egressPort];
    if (!port.queueManager->IsForwarding())
    {
        NS_LOG_INFO("Egress port " << egressPort << " is not in forwarding state - dropping.");
        m_portDropTrace(packet);
        return;
    }

    NS_LOG_LOGIC("Unicast " << src << " -> " << dst << ": port " << ingressPort << " -> port "
                            << egressPort);

    uint8_t priority = GetPacketPriority(packet);

    if (!port.queueManager->Enqueue(packet->Copy(), src, dst, protocol, priority))
    {
        NS_LOG_WARN("Port " << egressPort << " queue full - dropping unicast frame.");
        m_portDropTrace(packet);
    }
}

void
SwitchNetDevice::FloodFrame(uint32_t ingressPort,
                            Ptr<const Packet> packet,
                            uint16_t protocol,
                            Mac48Address src,
                            Mac48Address dst)
{
    NS_LOG_FUNCTION(this << ingressPort << src << dst);
    m_floodTrace(dst);

    for (auto& port : m_ports)
    {
        if (port.portIndex == ingressPort)
        {
            continue; // Never flood back out the ingress port.
        }
        if (!port.queueManager->IsForwarding())
        {
            NS_LOG_LOGIC("Skipping port " << port.portIndex << " (not forwarding).");
            continue;
        }

        NS_LOG_LOGIC("Flooding to port " << port.portIndex);

        uint8_t priority = GetPacketPriority(packet);
        if (!port.queueManager->Enqueue(packet->Copy(), src, dst, protocol, priority))
        {
            NS_LOG_WARN("Port " << port.portIndex << " queue full - flood copy dropped.");
            m_portDropTrace(packet);
        }
    }
}

uint32_t
SwitchNetDevice::FindPortIndex(Ptr<NetDevice> device) const
{
    for (const auto& port : m_ports)
    {
        if (port.device == device)
        {
            return port.portIndex;
        }
    }
    return UINT32_MAX;
}

uint8_t
SwitchNetDevice::GetPacketPriority(Ptr<const Packet> packet) const
{
    SocketPriorityTag tag;
    if (packet->PeekPacketTag(tag))
    {
        return tag.GetPriority();
    }
    return 0;
}

// NetDevice interface
void
SwitchNetDevice::SetIfIndex(const uint32_t index)
{
    m_ifIndex = index;
}

uint32_t
SwitchNetDevice::GetIfIndex() const
{
    return m_ifIndex;
}

Ptr<Channel>
SwitchNetDevice::GetChannel() const
{
    return m_channel;
}

void
SwitchNetDevice::SetAddress(Address address)
{
    m_address = Mac48Address::ConvertFrom(address);
}

Address
SwitchNetDevice::GetAddress() const
{
    return m_address;
}

bool
SwitchNetDevice::SetMtu(const uint16_t mtu)
{
    m_mtu = mtu;
    return true;
}

uint16_t
SwitchNetDevice::GetMtu() const
{
    return m_mtu;
}

bool
SwitchNetDevice::IsLinkUp() const
{
    for (const auto& port : m_ports)
    {
        if (port.device && port.device->IsLinkUp())
        {
            return true;
        }
    }
    return false;
}

void
SwitchNetDevice::AddLinkChangeCallback(Callback<void> callback)
{
    m_linkChangeCallbacks.ConnectWithoutContext(callback);
}

bool
SwitchNetDevice::IsBroadcast() const
{
    return true;
}

Address
SwitchNetDevice::GetBroadcast() const
{
    return Mac48Address::GetBroadcast();
}

bool
SwitchNetDevice::IsMulticast() const
{
    return true;
}

Address
SwitchNetDevice::GetMulticast(Ipv4Address multicastGroup) const
{
    return Mac48Address::GetMulticast(multicastGroup);
}

Address
SwitchNetDevice::GetMulticast(Ipv6Address addr) const
{
    return Mac48Address::GetMulticast(addr);
}

bool
SwitchNetDevice::IsPointToPoint() const
{
    return false;
}

bool
SwitchNetDevice::IsBridge() const
{
    return true;
}

bool
SwitchNetDevice::Send(Ptr<Packet> packet, const Address& dest, uint16_t protocolNumber)
{
    return SendFrom(packet, m_address, dest, protocolNumber);
}

bool
SwitchNetDevice::SendFrom(Ptr<Packet> packet,
                          const Address& src,
                          const Address& dest,
                          uint16_t protocolNumber)
{
    NS_LOG_FUNCTION(this << packet << src << dest << protocolNumber);

    if (m_ports.empty())
    {
        NS_LOG_WARN("SendFrom(): switch has no ports; dropping packet.");
        m_portDropTrace(packet);
        return false;
    }

    Mac48Address dst48 = Mac48Address::ConvertFrom(dest);

    if (!dst48.IsGroup())
    {
        uint32_t egressPort = UINT32_MAX;
        if (m_macTable->Lookup(dst48, egressPort))
        {
            auto& port = m_ports[egressPort];
            if (!port.queueManager->IsForwarding())
            {
                m_portDropTrace(packet);
                return false;
            }
            uint8_t priority = GetPacketPriority(packet);
            return port.queueManager->Enqueue(packet->Copy(),
                                              Mac48Address::ConvertFrom(src),
                                              dst48,
                                              protocolNumber,
                                              priority);
        }
    }

    // Flood if unknown unicast or group address.
    for (auto& port : m_ports)
    {
        if (port.queueManager->IsForwarding())
        {
            uint8_t priority = GetPacketPriority(packet);
            if (!port.queueManager->Enqueue(packet->Copy(),
                                            Mac48Address::ConvertFrom(src),
                                            dst48,
                                            protocolNumber,
                                            priority))
            {
                m_portDropTrace(packet);
            }
        }
    }
    return true;
}

Ptr<Node>
SwitchNetDevice::GetNode() const
{
    return m_node;
}

void
SwitchNetDevice::SetNode(Ptr<Node> node)
{
    m_node = node;
}

bool
SwitchNetDevice::NeedsArp() const
{
    return true;
}

void
SwitchNetDevice::SetReceiveCallback(NetDevice::ReceiveCallback cb)
{
    m_rxCallback = cb;
}

void
SwitchNetDevice::SetPromiscReceiveCallback(NetDevice::PromiscReceiveCallback cb)
{
    m_promiscRxCallback = cb;
}

bool
SwitchNetDevice::SupportsSendFrom() const
{
    return true;
}

void
SwitchNetDevice::NotifyLinkChange()
{
    NS_LOG_FUNCTION(this);
    m_linkChangeCallbacks();
}

} // namespace ns3
