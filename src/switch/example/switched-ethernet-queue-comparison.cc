/*
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Minimal switched Ethernet queue comparison example.
 */

#include "ns3/core-module.h"
#include "ns3/ethernet-helper.h"
#include "ns3/network-module.h"
#include "ns3/socket.h"
#include "ns3/switch-helper.h"
#include "ns3/switch-net-device.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("SwitchedEthernetQueueComparison");

struct RxStats
{
    uint32_t lowCount{0};
    uint32_t highCount{0};

    bool Receive(Ptr<NetDevice> /*dev*/,
                 Ptr<const Packet> pkt,
                 uint16_t /*proto*/,
                 const Address& /*src*/)
    {
        SocketPriorityTag tag;
        uint8_t prio = 0;
        if (pkt->PeekPacketTag(tag))
        {
            prio = tag.GetPriority();
        }

        if (prio >= 1)
        {
            ++highCount;
        }
        else
        {
            ++lowCount;
        }
        return true;
    }
};

static void
SendBurst(Ptr<NetDevice> dev,
          Address dst,
          uint8_t priority,
          uint32_t count,
          Time start,
          Time spacing)
{
    for (uint32_t i = 0; i < count; ++i)
    {
        Simulator::Schedule(start + i * spacing, [dev, dst, priority]() {
            Ptr<Packet> p = Create<Packet>(512);
            SocketPriorityTag tag;
            tag.SetPriority(priority);
            p->AddPacketTag(tag);
            dev->Send(p, dst, 0x0800);
        });
    }
}

static void
RunScenario(const std::string& label, const std::string& queueType, bool useWrr)
{
    NS_LOG_UNCOND("=== " << label << " ===");

    NodeContainer hosts;
    hosts.Create(2);
    Ptr<Node> switchNode = CreateObject<Node>();

    EthernetHelper eth;
    eth.SetChannelAttribute("DataRate", StringValue("100Mbps"));
    eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(200)));
    eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

    NetDeviceContainer switchPorts;
    NetDeviceContainer hostDevices;
    for (uint32_t i = 0; i < 2; ++i)
    {
        NetDeviceContainer link = eth.Install(hosts.Get(i), switchNode);
        hostDevices.Add(link.Get(0));
        switchPorts.Add(link.Get(1));
    }

    SwitchHelper sw;
    sw.SetDefaultQueueType(queueType);
    if (useWrr)
    {
        sw.SetScheduler("ns3::WrrScheduler",
                        "NumQueues",
                        UintegerValue(2),
                        "Weights",
                        StringValue("1 3"));
    }

    NetDeviceContainer switchDevices = sw.Install(switchNode, switchPorts);
    Ptr<SwitchNetDevice> swDev = switchDevices.Get(0)->GetObject<SwitchNetDevice>();
    NS_ABORT_MSG_IF(!swDev, "Switch install failed");

    RxStats stats;
    hostDevices.Get(1)->SetReceiveCallback(MakeCallback(&RxStats::Receive, &stats));

    Address dst = hostDevices.Get(1)->GetAddress();

    // Interleaved low- and high-priority bursts.
    SendBurst(hostDevices.Get(0), dst, 0, 80, MicroSeconds(1), MicroSeconds(5));
    SendBurst(hostDevices.Get(0), dst, 1, 80, MicroSeconds(1), MicroSeconds(5));

    Simulator::Stop(MilliSeconds(5));
    Simulator::Run();
    Simulator::Destroy();

    NS_LOG_UNCOND("  Low-priority received:  " << stats.lowCount);
    NS_LOG_UNCOND("  High-priority received: " << stats.highCount);
}

int
main(int argc, char* argv[])
{
    CommandLine cmd(__FILE__);
    cmd.Parse(argc, argv);

    RunScenario("FIFO (single queue)", "ns3::SwitchSingleQueuePort", false);
    RunScenario("WRR (two queues)", "ns3::SwitchMultiQueuePort", true);

    return 0;
}
