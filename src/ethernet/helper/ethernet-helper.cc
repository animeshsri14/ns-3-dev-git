/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "ethernet-helper.h"

#include "ns3/abort.h"
#include "ns3/config.h"
#include "ns3/ethernet-net-device.h"
#include "ns3/log.h"
#include "ns3/mac48-address.h"
#include "ns3/names.h"
#include "ns3/net-device-queue-interface.h"
#include "ns3/packet.h"
#include "ns3/queue.h"
#include "ns3/simulator.h"
#include "ns3/string.h"
#include "ns3/trace-helper.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("EthernetHelper");

EthernetHelper::EthernetHelper()
    : m_errorModel(nullptr)
{
    m_queueFactory.SetTypeId("ns3::DropTailQueue<Packet>");
    m_deviceFactory.SetTypeId("ns3::EthernetNetDevice");
    m_channelFactory.SetTypeId("ns3::EthernetChannel");
}

void
EthernetHelper::SetDeviceAttribute(const std::string& n1, const AttributeValue& v1)
{
    m_deviceFactory.Set(n1, v1);
}

void
EthernetHelper::SetChannelAttribute(const std::string& n1, const AttributeValue& v1)
{
    m_channelFactory.Set(n1, v1);
}

void
EthernetHelper::SetQueue(const std::string& type,
                         const std::string& n1,
                         const AttributeValue& v1,
                         const std::string& n2,
                         const AttributeValue& v2,
                         const std::string& n3,
                         const AttributeValue& v3,
                         const std::string& n4,
                         const AttributeValue& v4)
{
    std::string resolvedType = type;
    QueueBase::AppendItemTypeIfNotPresent(resolvedType, "Packet");
    m_queueFactory.SetTypeId(resolvedType);
    if (!n1.empty())
    {
        m_queueFactory.Set(n1, v1);
    }
    if (!n2.empty())
    {
        m_queueFactory.Set(n2, v2);
    }
    if (!n3.empty())
    {
        m_queueFactory.Set(n3, v3);
    }
    if (!n4.empty())
    {
        m_queueFactory.Set(n4, v4);
    }
}

void
EthernetHelper::SetDeviceErrorModel(Ptr<ErrorModel> em)
{
    m_errorModel = em;
}

Ptr<EthernetNetDevice>
EthernetHelper::InstallPriv(Ptr<Node> node) const
{
    Ptr<EthernetNetDevice> dev = m_deviceFactory.Create<EthernetNetDevice>();
    dev->SetAddress(Mac48Address::Allocate());

    // Attach TX queue
    Ptr<Queue<Packet>> queue = m_queueFactory.Create<Queue<Packet>>();
    dev->SetQueue(queue);

    // Optional error model
    if (m_errorModel)
    {
        dev->SetReceiveErrorModel(m_errorModel);
    }

    // Wire the device into the node
    node->AddDevice(dev);
    return dev;
}

NetDeviceContainer
EthernetHelper::Install(const NodeContainer& c) const
{
    NS_LOG_FUNCTION(this);

    Ptr<EthernetChannel> channel = m_channelFactory.Create<EthernetChannel>();

    NetDeviceContainer container;
    for (auto i = c.Begin(); i != c.End(); ++i)
    {
        Ptr<EthernetNetDevice> dev = InstallPriv(*i);
        dev->Attach(channel);
        container.Add(dev);
    }
    return container;
}

NetDeviceContainer
EthernetHelper::Install(Ptr<Node> a, Ptr<Node> b) const
{
    NodeContainer nc;
    nc.Add(a);
    nc.Add(b);
    return Install(nc);
}

// ---------------------------------------------------------------------------
// PCAP tracing
// ---------------------------------------------------------------------------

void
EthernetHelper::EnablePcapInternal(std::string prefix,
                                   Ptr<NetDevice> nd,
                                   bool promiscuous,
                                   bool explicitFilename)
{
    Ptr<EthernetNetDevice> device = nd->GetObject<EthernetNetDevice>();
    if (!device)
    {
        NS_LOG_INFO("EthernetHelper::EnablePcapInternal(): Device "
                    << nd << " not of type ns3::EthernetNetDevice");
        return;
    }

    PcapHelper pcapHelper;
    std::string filename;
    if (explicitFilename)
    {
        filename = prefix;
    }
    else
    {
        filename = pcapHelper.GetFilenameFromDevice(prefix, nd);
    }

    Ptr<PcapFileWrapper> file =
        pcapHelper.CreateFile(filename, std::ios::out, PcapHelper::DLT_EN10MB);

    if (promiscuous)
    {
        pcapHelper.HookDefaultSink<EthernetNetDevice>(device, "PromiscSniffer", file);
    }
    else
    {
        pcapHelper.HookDefaultSink<EthernetNetDevice>(device, "Sniffer", file);
    }
}

// ---------------------------------------------------------------------------
// ASCII tracing
// ---------------------------------------------------------------------------

static void
AsciiTxEvent(Ptr<OutputStreamWrapper> stream, std::string path, Ptr<const Packet> packet)
{
    *stream->GetStream() << "t " << Simulator::Now().GetSeconds() << " " << path << " " << *packet
                         << std::endl;
}

static void
AsciiRxEvent(Ptr<OutputStreamWrapper> stream, std::string path, Ptr<const Packet> packet)
{
    *stream->GetStream() << "r " << Simulator::Now().GetSeconds() << " " << path << " " << *packet
                         << std::endl;
}

static void
AsciiDropEvent(Ptr<OutputStreamWrapper> stream, std::string path, Ptr<const Packet> packet)
{
    *stream->GetStream() << "d " << Simulator::Now().GetSeconds() << " " << path << " " << *packet
                         << std::endl;
}

void
EthernetHelper::EnableAsciiInternal(Ptr<OutputStreamWrapper> stream,
                                    std::string prefix,
                                    Ptr<NetDevice> nd,
                                    bool explicitFilename)
{
    Ptr<EthernetNetDevice> device = nd->GetObject<EthernetNetDevice>();
    if (!device)
    {
        NS_LOG_INFO("EthernetHelper::EnableAsciiInternal(): Device "
                    << nd << " not of type ns3::EthernetNetDevice");
        return;
    }

    // If no stream was provided, create our own file
    Ptr<OutputStreamWrapper> theStream = stream;
    if (!theStream)
    {
        AsciiTraceHelper asciiHelper;
        std::string filename;
        if (explicitFilename)
        {
            filename = prefix;
        }
        else
        {
            filename = asciiHelper.GetFilenameFromDevice(prefix, nd);
        }
        theStream = asciiHelper.CreateFileStream(filename);
    }

    // Obtain the config path for this device
    std::ostringstream oss;
    oss << "/NodeList/" << nd->GetNode()->GetId() << "/DeviceList/" << nd->GetIfIndex()
        << "/$ns3::EthernetNetDevice";
    std::string devPath = oss.str();

    // Hook MacTx, MacRx, MacTxDrop
    Config::ConnectWithoutContext(devPath + "/MacTx",
                                  MakeBoundCallback(&AsciiTxEvent, theStream, devPath + "/MacTx"));

    Config::ConnectWithoutContext(devPath + "/MacRx",
                                  MakeBoundCallback(&AsciiRxEvent, theStream, devPath + "/MacRx"));

    Config::ConnectWithoutContext(
        devPath + "/MacTxDrop",
        MakeBoundCallback(&AsciiDropEvent, theStream, devPath + "/MacTxDrop"));
}

} // namespace ns3
