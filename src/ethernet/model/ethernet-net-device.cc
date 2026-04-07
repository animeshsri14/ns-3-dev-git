/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "ethernet-net-device.h"

#include "ethernet-channel.h"

#include "ns3/drop-tail-queue.h"
#include "ns3/enum.h"
#include "ns3/ethernet-header.h"
#include "ns3/ethernet-trailer.h"
#include "ns3/ipv4-address.h"
#include "ns3/ipv6-address.h"
#include "ns3/log.h"
#include "ns3/mac48-address.h"
#include "ns3/pointer.h"
#include "ns3/queue.h"
#include "ns3/simulator.h"
#include "ns3/uinteger.h"

#include <algorithm>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("EthernetNetDevice");
NS_OBJECT_ENSURE_REGISTERED(EthernetNetDevice);

TypeId
EthernetNetDevice::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::EthernetNetDevice")
            .SetParent<NetDevice>()
            .SetGroupName("Ethernet")
            .AddConstructor<EthernetNetDevice>()
            .AddAttribute(
                "Mtu",
                "Maximum payload size in bytes that this device will transmit.",
                UintegerValue(DEFAULT_MTU),
                MakeUintegerAccessor(&EthernetNetDevice::SetMtu, &EthernetNetDevice::GetMtu),
                MakeUintegerChecker<uint16_t>())
            .AddAttribute("DuplexMode",
                          "Full-duplex (independent TX/RX) or half-duplex (CSMA/CD).",
                          EnumValue(FULL_DUPLEX),
                          MakeEnumAccessor<DuplexMode>(&EthernetNetDevice::SetDuplexMode,
                                                       &EthernetNetDevice::GetDuplexMode),
                          MakeEnumChecker(FULL_DUPLEX, "FullDuplex", HALF_DUPLEX, "HalfDuplex"))
            .AddAttribute(
                "TxQueue",
                "Transmit queue attached to this device.",
                PointerValue(),
                MakePointerAccessor(&EthernetNetDevice::SetQueue, &EthernetNetDevice::GetQueue),
                MakePointerChecker<Queue<Packet>>())
            .AddAttribute("ReceiveErrorModel",
                          "Optional receive error model; null disables error injection.",
                          PointerValue(),
                          MakePointerAccessor(&EthernetNetDevice::m_receiveErrorModel),
                          MakePointerChecker<ErrorModel>())
            // Trace sources
            .AddTraceSource("MacTx",
                            "Packet accepted by the device for transmission.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_macTxTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("MacTxDrop",
                            "Packet dropped before transmission (queue overflow or abort).",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_macTxDropTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("MacPromiscRx",
                            "Packet received (promiscuous); fired before address filter.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_macPromiscRxTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("MacRx",
                            "Packet delivered to the local protocol stack.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_macRxTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("MacTxBackoff",
                            "CSMA/CD backoff initiated (half-duplex only).",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_macTxBackoffTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("PhyTxBegin",
                            "Frame serialization onto the channel has started.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_phyTxBeginTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("PhyTxEnd",
                            "Frame serialization onto the channel has completed.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_phyTxEndTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("PhyTxDrop",
                            "Frame dropped during transmission (CSMA/CD abort).",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_phyTxDropTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("PhyRxEnd",
                            "Frame fully received from the channel (before error model).",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_phyRxEndTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("PhyRxDrop",
                            "Frame dropped on receive (error model or RX path disabled).",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_phyRxDropTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("Sniffer",
                            "Non-promiscuous sniffer: fires on locally-destined TX and RX.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_snifferTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("PromiscSniffer",
                            "Promiscuous sniffer: fires on all TX and RX frames.",
                            MakeTraceSourceAccessor(&EthernetNetDevice::m_promiscSnifferTrace),
                            "ns3::Packet::TracedCallback");
    return tid;
}

EthernetNetDevice::EthernetNetDevice()
    : m_channel(nullptr),
      m_queue(nullptr),
      m_currentPkt(nullptr),
      m_receiveErrorModel(nullptr),
      m_txMachineState(READY),
      m_deviceId(0),
      m_duplexMode(FULL_DUPLEX),
      m_sendEnable(true),
      m_receiveEnable(true),
      m_bps(DataRate("1Gbps")),
      m_tInterframeGap(NanoSeconds(0)),
      m_slotTime(NanoSeconds(0)),
      m_node(nullptr),
      m_ifIndex(0),
      m_linkUp(false),
      m_mtu(DEFAULT_MTU)
{
    NS_LOG_FUNCTION(this);
}

EthernetNetDevice::~EthernetNetDevice()
{
    NS_LOG_FUNCTION(this);
}

void
EthernetNetDevice::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_channel = nullptr;
    m_queue = nullptr;
    m_currentPkt = nullptr;
    m_receiveErrorModel = nullptr;
    m_node = nullptr;
    NetDevice::DoDispose();
}

void
EthernetNetDevice::SetInterframeGap(Time t)
{
    NS_LOG_FUNCTION(this << t);
    m_tInterframeGap = t;
}

bool
EthernetNetDevice::Attach(Ptr<EthernetChannel> channel)
{
    NS_LOG_FUNCTION(this << channel);
    NS_ASSERT(channel);

    m_channel = channel;
    m_bps = channel->GetDataRate();
    m_deviceId = static_cast<uint32_t>(channel->Attach(this));

    // IEEE 802.3: IFG = 96 bit-times.
    m_tInterframeGap = m_bps.CalculateBitsTxTime(96);

    // One backoff quantum = 512 bit-times.
    m_slotTime = m_bps.CalculateBitsTxTime(512);
    m_backoff.SetSlotTime(m_slotTime);

    NotifyLinkUp();
    return true;
}

void
EthernetNetDevice::SetQueue(Ptr<Queue<Packet>> queue)
{
    NS_LOG_FUNCTION(this << queue);
    m_queue = queue;
}

Ptr<Queue<Packet>>
EthernetNetDevice::GetQueue() const
{
    return m_queue;
}

void
EthernetNetDevice::SetReceiveErrorModel(Ptr<ErrorModel> em)
{
    NS_LOG_FUNCTION(this << em);
    m_receiveErrorModel = em;
}

void
EthernetNetDevice::SetDuplexMode(DuplexMode mode)
{
    NS_LOG_FUNCTION(this << static_cast<int>(mode));
    m_duplexMode = mode;
}

EthernetNetDevice::DuplexMode
EthernetNetDevice::GetDuplexMode() const
{
    return m_duplexMode;
}

void
EthernetNetDevice::SetSendEnable(bool enable)
{
    NS_LOG_FUNCTION(this << enable);
    m_sendEnable = enable;
}

bool
EthernetNetDevice::IsSendEnabled() const
{
    return m_sendEnable;
}

void
EthernetNetDevice::SetReceiveEnable(bool enable)
{
    NS_LOG_FUNCTION(this << enable);
    m_receiveEnable = enable;
}

bool
EthernetNetDevice::IsReceiveEnabled() const
{
    return m_receiveEnable;
}

// Frame construction / deconstruction

void
EthernetNetDevice::AddHeader(Ptr<Packet> p,
                             Mac48Address source,
                             Mac48Address dest,
                             uint16_t protocolNumber)
{
    NS_LOG_FUNCTION(this << p << source << dest << protocolNumber);

    EthernetHeader hdr;
    hdr.SetSource(source);
    hdr.SetDestination(dest);

    // Pad the payload to the Ethernet II minimum.
    if (p->GetSize() < MIN_PAYLOAD_DIX)
    {
        Ptr<Packet> padding = Create<Packet>(MIN_PAYLOAD_DIX - p->GetSize());
        p->AddAtEnd(padding);
    }

    hdr.SetLengthType(protocolNumber);
    p->AddHeader(hdr);

    EthernetTrailer trailer;
    if (Node::ChecksumEnabled())
    {
        trailer.EnableFcs(true);
        trailer.CalcFcs(p);
    }
    p->AddTrailer(trailer);
}

bool
EthernetNetDevice::ProcessHeader(Ptr<Packet> p,
                                 Mac48Address& src,
                                 Mac48Address& dst,
                                 uint16_t& protocol)
{
    NS_LOG_FUNCTION(this << p);

    EthernetTrailer trailer;
    p->RemoveTrailer(trailer);
    if (Node::ChecksumEnabled() && !trailer.CheckFcs(p))
    {
        NS_LOG_WARN("FCS check failed; frame discarded.");
        return false;
    }

    EthernetHeader hdr;
    p->RemoveHeader(hdr);
    src = hdr.GetSource();
    dst = hdr.GetDestination();
    uint16_t field = hdr.GetLengthType();

    // DIX/EtherType only in this barebones model.
    if (field <= 1500)
    {
        NS_LOG_WARN("802.3 length field not supported; dropping frame.");
        return false;
    }

    protocol = field;
    return true;
}

// Send paths

bool
EthernetNetDevice::Send(Ptr<Packet> packet, const Address& dest, uint16_t protocolNumber)
{
    NS_LOG_FUNCTION(this << packet << dest << protocolNumber);
    return SendFrom(packet, m_address, dest, protocolNumber);
}

bool
EthernetNetDevice::SendFrom(Ptr<Packet> packet,
                            const Address& source,
                            const Address& dest,
                            uint16_t protocolNumber)
{
    NS_LOG_FUNCTION(this << packet << source << dest << protocolNumber);

    if (!m_queue)
    {
        NS_LOG_ERROR("No TX queue attached; packet dropped.");
        m_macTxDropTrace(packet);
        return false;
    }

    if (!m_channel)
    {
        NS_LOG_ERROR("No channel attached; packet dropped.");
        m_macTxDropTrace(packet);
        return false;
    }

    if (!m_sendEnable)
    {
        NS_LOG_WARN("TX path disabled; packet dropped.");
        m_macTxDropTrace(packet);
        return false;
    }

    if (!m_linkUp)
    {
        NS_LOG_WARN("Link is down; packet dropped.");
        m_macTxDropTrace(packet);
        return false;
    }

    // Enforce MTU: compare payload size before encapsulation headers are added.
    if (packet->GetSize() > m_mtu)
    {
        NS_LOG_WARN("Payload (" << packet->GetSize() << " bytes) exceeds MTU (" << m_mtu
                                << "); packet dropped.");
        m_macTxDropTrace(packet);
        return false;
    }

    Mac48Address dst = Mac48Address::ConvertFrom(dest);
    Mac48Address src = Mac48Address::ConvertFrom(source);

    AddHeader(packet, src, dst, protocolNumber);

    m_macTxTrace(packet);
    m_snifferTrace(packet);
    m_promiscSnifferTrace(packet);

    if (!m_queue->Enqueue(packet))
    {
        NS_LOG_WARN("TX queue full; packet dropped.");
        // MacTxDrop fires on the original payload, but the header has already
        // been added; fire it here for consistency with other ns-3 devices.
        m_macTxDropTrace(packet);
        return false;
    }

    if (m_txMachineState == READY)
    {
        m_currentPkt = m_queue->Dequeue();
        NS_ASSERT(m_currentPkt);
        TransmitStart();
    }

    return true;
}

// TX state machine

void
EthernetNetDevice::TransmitStart()
{
    NS_LOG_FUNCTION(this);
    NS_ASSERT(m_currentPkt);

    // Half-duplex: sense carrier; back off if the medium is busy.
    if (m_duplexMode == HALF_DUPLEX && m_channel->IsBusy())
    {
        if (m_backoff.MaxRetriesReached())
        {
            TransmitAbort();
            return;
        }

        m_txMachineState = BACKOFF;
        m_macTxBackoffTrace(m_currentPkt);

        m_backoff.IncrNumRetries();
        Time delay = m_backoff.GetBackoffTime();

        NS_LOG_LOGIC("Carrier busy; backoff for " << delay.As(Time::NS));
        Simulator::Schedule(delay, &EthernetNetDevice::TransmitStart, this);
        return;
    }

    // Attempt to claim the medium. For full-duplex this always succeeds;
    // for half-duplex a concurrent start by another device may reject us.
    const bool accepted =
        m_channel->TransmitStart(m_currentPkt, m_deviceId, m_duplexMode == FULL_DUPLEX);
    if (!accepted)
    {
        // Only reachable in half-duplex when another device won the race
        // between our carrier-sense check and our TransmitStart call.
        NS_ASSERT(m_duplexMode == HALF_DUPLEX);

        if (m_backoff.MaxRetriesReached())
        {
            TransmitAbort();
            return;
        }

        m_txMachineState = BACKOFF;
        m_macTxBackoffTrace(m_currentPkt);

        m_backoff.IncrNumRetries();
        Time delay = m_backoff.GetBackoffTime();

        NS_LOG_LOGIC("Channel rejected start; backoff for " << delay.As(Time::NS));
        Simulator::Schedule(delay, &EthernetNetDevice::TransmitStart, this);
        return;
    }

    m_txMachineState = BUSY;
    m_phyTxBeginTrace(m_currentPkt);

    Time txTime = m_bps.CalculateBytesTxTime(m_currentPkt->GetSize());
    NS_LOG_LOGIC("Transmitting " << m_currentPkt->GetSize() << " B; duration "
                                 << txTime.As(Time::NS));

    Simulator::Schedule(txTime, &EthernetNetDevice::TransmitCompleteEvent, this);
}

void
EthernetNetDevice::TransmitCompleteEvent()
{
    NS_LOG_FUNCTION(this);
    NS_ASSERT(m_txMachineState == BUSY);

    m_phyTxEndTrace(m_currentPkt);
    m_channel->TransmitEnd(m_deviceId);

    // Successful transmission: reset the CSMA/CD backoff counter.
    m_backoff.ResetBackoffTime();

    m_txMachineState = GAP;
    Simulator::Schedule(m_tInterframeGap, &EthernetNetDevice::TransmitReadyEvent, this);
}

void
EthernetNetDevice::TransmitReadyEvent()
{
    NS_LOG_FUNCTION(this);
    NS_ASSERT(m_txMachineState == GAP);

    m_txMachineState = READY;

    m_currentPkt = m_queue->Dequeue();
    if (m_currentPkt)
    {
        TransmitStart();
    }
}

void
EthernetNetDevice::TransmitAbort()
{
    NS_LOG_FUNCTION(this);
    NS_LOG_WARN("CSMA/CD: max retries reached; dropping UID " << m_currentPkt->GetUid());

    m_macTxDropTrace(m_currentPkt);
    m_phyTxDropTrace(m_currentPkt);
    m_currentPkt = nullptr;
    m_backoff.ResetBackoffTime();

    m_txMachineState = GAP;
    Simulator::Schedule(m_tInterframeGap, &EthernetNetDevice::TransmitReadyEvent, this);
}

// Receive path

void
EthernetNetDevice::Receive(Ptr<const Packet> packet, Ptr<EthernetNetDevice> sender)
{
    NS_LOG_FUNCTION(this << packet << sender);
    NS_LOG_INFO("UID " << packet->GetUid());

    m_phyRxEndTrace(packet);

    if (!m_receiveEnable)
    {
        NS_LOG_LOGIC("RX path disabled; frame dropped.");
        m_phyRxDropTrace(packet);
        return;
    }

    Ptr<Packet> p = packet->Copy();

    if (m_receiveErrorModel && m_receiveErrorModel->IsCorrupt(p))
    {
        NS_LOG_LOGIC("Error model: frame corrupted; dropping.");
        m_phyRxDropTrace(p);
        return;
    }

    m_promiscSnifferTrace(p);
    m_snifferTrace(p);

    Mac48Address src;
    Mac48Address dst;
    uint16_t protocol;

    if (!ProcessHeader(p, src, dst, protocol))
    {
        m_phyRxDropTrace(p);
        return;
    }

    PacketType packetType = PACKET_OTHERHOST;
    if (dst == m_address)
    {
        packetType = PACKET_HOST;
    }
    else if (dst.IsBroadcast())
    {
        packetType = PACKET_BROADCAST;
    }
    else if (dst.IsGroup())
    {
        packetType = PACKET_MULTICAST;
    }

    // Promiscuous callback fires for every frame regardless of destination.
    if (!m_promiscRxCallback.IsNull())
    {
        m_macPromiscRxTrace(p);
        m_promiscRxCallback(this, p, protocol, src, dst, packetType);
    }

    // Deliver frames addressed to us, all broadcasts, and all multicasts.
    if (packetType != PACKET_OTHERHOST)
    {
        m_macRxTrace(p);
        if (!m_rxCallback.IsNull())
        {
            m_rxCallback(this, p, protocol, src);
        }
    }
    else
    {
        NS_LOG_LOGIC("Frame not addressed to this device; discarding.");
    }
}

// Link management

void
EthernetNetDevice::NotifyLinkUp()
{
    NS_LOG_FUNCTION(this);
    m_linkUp = true;
    m_linkChangeCallbacks();
}

// NetDevice interface

void
EthernetNetDevice::SetIfIndex(uint32_t index)
{
    m_ifIndex = index;
}

uint32_t
EthernetNetDevice::GetIfIndex() const
{
    return m_ifIndex;
}

Ptr<Channel>
EthernetNetDevice::GetChannel() const
{
    return m_channel;
}

bool
EthernetNetDevice::SetMtu(uint16_t mtu)
{
    m_mtu = mtu;
    return true;
}

uint16_t
EthernetNetDevice::GetMtu() const
{
    return static_cast<uint16_t>(m_mtu);
}

void
EthernetNetDevice::SetAddress(Address address)
{
    m_address = Mac48Address::ConvertFrom(address);
}

Address
EthernetNetDevice::GetAddress() const
{
    return m_address;
}

bool
EthernetNetDevice::IsLinkUp() const
{
    return m_linkUp;
}

void
EthernetNetDevice::AddLinkChangeCallback(Callback<void> callback)
{
    m_linkChangeCallbacks.ConnectWithoutContext(callback);
}

bool
EthernetNetDevice::IsBroadcast() const
{
    return true;
}

Address
EthernetNetDevice::GetBroadcast() const
{
    return Mac48Address::GetBroadcast();
}

bool
EthernetNetDevice::IsMulticast() const
{
    return true;
}

Address
EthernetNetDevice::GetMulticast(Ipv4Address group) const
{
    return Mac48Address::GetMulticast(group);
}

Address
EthernetNetDevice::GetMulticast(Ipv6Address addr) const
{
    return Mac48Address::GetMulticast(addr);
}

bool
EthernetNetDevice::IsPointToPoint() const
{
    // Return false so the IP layer does not bypass ARP. This is necessary for
    // correct operation on multi-device segments and in switch topologies.
    return false;
}

bool
EthernetNetDevice::IsBridge() const
{
    return false;
}

Ptr<Node>
EthernetNetDevice::GetNode() const
{
    return m_node;
}

void
EthernetNetDevice::SetNode(Ptr<Node> node)
{
    m_node = node;
}

bool
EthernetNetDevice::NeedsArp() const
{
    return true;
}

void
EthernetNetDevice::SetReceiveCallback(NetDevice::ReceiveCallback cb)
{
    m_rxCallback = cb;
}

void
EthernetNetDevice::SetPromiscReceiveCallback(NetDevice::PromiscReceiveCallback cb)
{
    m_promiscRxCallback = cb;
}

bool
EthernetNetDevice::SupportsSendFrom() const
{
    return true;
}

int64_t
EthernetNetDevice::AssignStreams(int64_t stream)
{
    NS_LOG_FUNCTION(this << stream);
    if (m_duplexMode == HALF_DUPLEX)
    {
        return m_backoff.AssignStreams(stream);
    }
    return 0;
}

} // namespace ns3
