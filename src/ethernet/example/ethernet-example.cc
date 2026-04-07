/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

//
// ethernet-example.cc
//
// Three scenarios exercising the ns-3 Ethernet module.
//
//  Scenario A - Full-duplex hub segment at 1 Gbps.
//               One server and four clients share a single EthernetChannel.
//               Full-duplex mode disables collision detection; the channel
//               delivers each frame to every other device and MAC-address
//               filtering at the receiver discards non-matching frames.
//               The server sends a 1 MiB TCP bulk flow to each client.
//
//  Scenario B - Half-duplex 10 Mbps with CSMA/CD.
//               Three nodes share one channel.  Two simultaneous UDP echo
//               clients contend for the medium and exercise the binary
//               exponential backoff engine.
//
// Usage:
//   ./ns3 run ethernet-example
//   ./ns3 run "ethernet-example --scenario=B --pcap=true"
//   ./ns3 run "ethernet-example --scenario=ALL --verbose=true"
//
// Topology (Scenario A):
//
//   server --------------|
//   client0 -------------|
//   client1 -------------|-- EthernetChannel  1 Gbps, full-duplex
//   client2 -------------|
//   client3 -------------|
//
// Topology (Scenario B):
//
//   node0 ---------------|
//   node1 ---------------|-- EthernetChannel  10 Mbps, half-duplex
//   node2 ---------------|
//

#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/ethernet-helper.h"
#include "ns3/ethernet-net-device.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("EthernetExample");

// Common helpers

static void
PrintRxStats(Ptr<PacketSink> sink, const std::string& label)
{
    NS_LOG_UNCOND(label << ": received " << sink->GetTotalRx() << " bytes");
}

// Scenario A: 1 Gbps full-duplex hub segment, TCP bulk transfer

static void
RunScenarioA(bool pcap)
{
    NS_LOG_UNCOND("=== Scenario A: 1 Gbps full-duplex hub segment ===");

    constexpr uint32_t nClients = 4;
    constexpr double stopTime = 5.0;

    NodeContainer server;
    server.Create(1);

    NodeContainer clients;
    clients.Create(nClients);

    NodeContainer all;
    all.Add(server);
    all.Add(clients);

    EthernetHelper eth;
    eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
    eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(500)));
    eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

    NetDeviceContainer devices = eth.Install(all);

    InternetStackHelper stack;
    stack.Install(all);

    Ipv4AddressHelper address;
    address.SetBase("10.1.1.0", "255.255.255.0");
    Ipv4InterfaceContainer ifaces = address.Assign(devices);

    // BulkSend from server to each client concurrently.
    constexpr uint16_t basePort = 9000;
    for (uint32_t i = 0; i < nClients; ++i)
    {
        PacketSinkHelper sink("ns3::TcpSocketFactory",
                              InetSocketAddress(Ipv4Address::GetAny(), basePort + i));
        ApplicationContainer sinkApp = sink.Install(clients.Get(i));
        sinkApp.Start(Seconds(0.5));
        sinkApp.Stop(Seconds(stopTime));

        BulkSendHelper source("ns3::TcpSocketFactory",
                              InetSocketAddress(ifaces.GetAddress(1 + i), basePort + i));
        source.SetAttribute("MaxBytes", UintegerValue(1 * 1024 * 1024));
        ApplicationContainer sourceApp = source.Install(server.Get(0));
        sourceApp.Start(Seconds(1.0));
        sourceApp.Stop(Seconds(stopTime));

        Ptr<PacketSink> sinkPtr = sinkApp.Get(0)->GetObject<PacketSink>();
        std::ostringstream label;
        label << "  client" << i << " (TCP bulk)";
        Simulator::Schedule(Seconds(stopTime), &PrintRxStats, sinkPtr, label.str());
    }

    if (pcap)
    {
        eth.EnablePcapAll("ethernet-A");
    }

    Simulator::Stop(Seconds(stopTime + 0.1));
    Simulator::Run();
    Simulator::Destroy();
}

// Scenario B: 10 Mbps half-duplex, CSMA/CD, UDP echo

static void
RunScenarioB(bool pcap)
{
    NS_LOG_UNCOND("=== Scenario B: 10 Mbps half-duplex CSMA/CD ===");

    constexpr double stopTime = 3.0;

    NodeContainer nodes;
    nodes.Create(3);

    EthernetHelper eth;
    eth.SetChannelAttribute("DataRate", StringValue("10Mbps"));
    eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(2000)));
    eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::HALF_DUPLEX));

    NetDeviceContainer devices = eth.Install(nodes);

    InternetStackHelper stack;
    stack.Install(nodes);

    Ipv4AddressHelper address;
    address.SetBase("10.2.1.0", "255.255.255.0");
    Ipv4InterfaceContainer ifaces = address.Assign(devices);

    // Echo server on node 2.
    UdpEchoServerHelper echoServer(7);
    ApplicationContainer serverApp = echoServer.Install(nodes.Get(2));
    serverApp.Start(Seconds(0.5));
    serverApp.Stop(Seconds(stopTime));

    // Two simultaneous clients on nodes 0 and 1, staggered by 1 ms to provoke
    // a collision shortly after t = 1 s and exercise backoff.
    for (uint32_t i = 0; i < 2; ++i)
    {
        UdpEchoClientHelper echoClient(ifaces.GetAddress(2), 7);
        echoClient.SetAttribute("MaxPackets", UintegerValue(100));
        echoClient.SetAttribute("Interval", TimeValue(MilliSeconds(10)));
        echoClient.SetAttribute("PacketSize", UintegerValue(512));

        ApplicationContainer clientApp = echoClient.Install(nodes.Get(i));
        clientApp.Start(Seconds(1.0 + i * 0.001));
        clientApp.Stop(Seconds(stopTime));
    }

    if (pcap)
    {
        eth.EnablePcapAll("ethernet-B");
    }

    Simulator::Stop(Seconds(stopTime + 0.1));
    Simulator::Run();
    Simulator::Destroy();
}

int
main(int argc, char* argv[])
{
    std::string scenario = "A";
    bool pcap = false;
    bool verbose = false;

    CommandLine cmd(__FILE__);
    cmd.AddValue("scenario", "Scenario to run: A, B, or ALL", scenario);
    cmd.AddValue("pcap", "Enable pcap tracing", pcap);
    cmd.AddValue("verbose", "Enable verbose logging", verbose);
    cmd.Parse(argc, argv);

    if (verbose)
    {
        LogComponentEnable("EthernetNetDevice", LOG_LEVEL_ALL);
        LogComponentEnable("EthernetChannel", LOG_LEVEL_ALL);
        LogComponentEnable("EthernetBackoff", LOG_LEVEL_ALL);
        LogComponentEnable("EthernetHelper", LOG_LEVEL_ALL);
    }

    if (scenario == "A" || scenario == "ALL")
    {
        RunScenarioA(pcap);
    }
    if (scenario == "B" || scenario == "ALL")
    {
        RunScenarioB(pcap);
    }
    return 0;
}
