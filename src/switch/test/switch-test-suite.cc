/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * switch-test-suite.cc
 *
 * Integration tests for the ns-3 switched Ethernet module.
 *
 * Test cases
 * ----------
 *  SwitchLearningIntegrationTest  - learns MACs; transitions from flood to
 * unicast forwarding SwitchPortStateTest            - blocked port does not
 * forward; frames queue; resume ok SwitchMacAgingTest             - aged-out
 * entries cause re-flooding; trace fires SwitchQueueOverflowTest        -
 * dropped frames when egress queue is full SwitchSchedulerTest            - WRR
 * scheduler installed via SwitchHelper
 */

#include "ns3/enum.h"
#include "ns3/ethernet-helper.h"
#include "ns3/net-device-container.h"
#include "ns3/node-container.h"
#include "ns3/node.h"
#include "ns3/nstime.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"
#include "ns3/string.h"
#include "ns3/switch-helper.h"
#include "ns3/switch-net-device.h"
#include "ns3/switch-port-queue-manager.h"
#include "ns3/switch-scheduler.h"
#include "ns3/test.h"
#include "ns3/uinteger.h"

#include <vector>

using namespace ns3;

namespace
{

struct RxCounter
{
    uint32_t count{0};

    bool Receive(Ptr<NetDevice> /* dev */,
                 Ptr<const Packet> /* pkt */,
                 uint16_t /* protocol */,
                 const Address& /* src */)
    {
        ++count;
        return true;
    }
};

struct PromiscRxCounter
{
    uint32_t count{0};

    bool Receive(Ptr<NetDevice> /* dev */,
                 Ptr<const Packet> /* pkt */,
                 uint16_t /* protocol */,
                 const Address& /* src */,
                 const Address& /* dst */,
                 NetDevice::PacketType /* type */)
    {
        ++count;
        return true;
    }
};

struct FloodCounter
{
    uint32_t count{0};

    void Record(Mac48Address /* dst */)
    {
        ++count;
    }
};

struct LearnCounter
{
    uint32_t count{0};

    void Record(Mac48Address /* mac */, uint32_t /* port */)
    {
        ++count;
    }
};

} // namespace

// ===========================================================================
// SwitchLearningIntegrationTest
// ===========================================================================
class SwitchLearningIntegrationTest : public TestCase
{
  public:
    SwitchLearningIntegrationTest()
        : TestCase("SwitchNetDevice: learns MACs and transitions from flood to "
                   "unicast forwarding")
    {
    }

    void DoRun() override
    {
        NodeContainer hosts;
        hosts.Create(3);
        Ptr<Node> switchNode = CreateObject<Node>();

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
        eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(250)));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

        NetDeviceContainer switchPorts;
        NetDeviceContainer hostDevices;
        for (uint32_t i = 0; i < hosts.GetN(); ++i)
        {
            NetDeviceContainer link = eth.Install(hosts.Get(i), switchNode);
            hostDevices.Add(link.Get(0));
            switchPorts.Add(link.Get(1));
        }

        SwitchHelper helper;
        helper.SetDefaultQueueType("ns3::SwitchSingleQueuePort");
        NetDeviceContainer switchDevices = helper.Install(switchNode, switchPorts);
        Ptr<SwitchNetDevice> sw = switchDevices.Get(0)->GetObject<SwitchNetDevice>();
        NS_TEST_ASSERT_MSG_NE(sw, nullptr, "SwitchHelper must install a SwitchNetDevice");

        // GetChannel() must now return a non-null BridgeChannel (fixed bug).
        NS_TEST_ASSERT_MSG_NE(sw->GetChannel(),
                              nullptr,
                              "SwitchNetDevice::GetChannel() must not return nullptr");

        RxCounter rxA;
        RxCounter rxB;
        PromiscRxCounter rxC;
        hostDevices.Get(0)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rxA));
        hostDevices.Get(1)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rxB));
        hostDevices.Get(2)->SetPromiscReceiveCallback(
            MakeCallback(&PromiscRxCounter::Receive, &rxC));

        FloodCounter flood;
        sw->TraceConnectWithoutContext("Flood", MakeCallback(&FloodCounter::Record, &flood));

        Address addrA = hostDevices.Get(0)->GetAddress();
        Address addrB = hostDevices.Get(1)->GetAddress();

        Simulator::Schedule(MicroSeconds(1), [&hostDevices, addrB]() {
            hostDevices.Get(0)->Send(Create<Packet>(128), addrB, 0x0800);
        });
        Simulator::Schedule(MicroSeconds(10), [&hostDevices, addrA]() {
            hostDevices.Get(1)->Send(Create<Packet>(128), addrA, 0x0800);
        });
        Simulator::Schedule(MicroSeconds(20), [&hostDevices, addrB]() {
            hostDevices.Get(0)->Send(Create<Packet>(128), addrB, 0x0800);
        });

        Simulator::Stop(MilliSeconds(1));
        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(flood.count, 1, "Only the first unknown unicast should be flooded");
        NS_TEST_ASSERT_MSG_EQ(rxA.count, 1, "Host A should receive only host B's reply");
        NS_TEST_ASSERT_MSG_EQ(rxB.count,
                              2,
                              "Host B should receive the flooded frame and the learned unicast");
        NS_TEST_ASSERT_MSG_EQ(rxC.count, 1, "Host C should receive only the initial flood");
        NS_TEST_ASSERT_MSG_EQ(sw->GetMacLearningTable()->GetSize(),
                              2,
                              "Switch should have learned two host MAC addresses");

        Simulator::Destroy();
    }
};

// ===========================================================================
// SwitchPortStateTest
// ===========================================================================
class SwitchPortStateTest : public TestCase
{
  public:
    SwitchPortStateTest()
        : TestCase("SwitchNetDevice: blocked egress port drops frames; "
                   "FORWARDING port delivers them")
    {
    }

    void DoRun() override
    {
        NodeContainer hosts;
        hosts.Create(2);
        Ptr<Node> switchNode = CreateObject<Node>();

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
        eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(100)));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

        NetDeviceContainer switchPorts;
        NetDeviceContainer hostDevices;
        for (uint32_t i = 0; i < 2; ++i)
        {
            NetDeviceContainer link = eth.Install(hosts.Get(i), switchNode);
            hostDevices.Add(link.Get(0));
            switchPorts.Add(link.Get(1));
        }

        SwitchHelper helper;
        helper.SetDefaultQueueType("ns3::SwitchSingleQueuePort");
        NetDeviceContainer switchDevices = helper.Install(switchNode, switchPorts);
        Ptr<SwitchNetDevice> sw = switchDevices.Get(0)->GetObject<SwitchNetDevice>();
        NS_TEST_ASSERT_MSG_NE(sw, nullptr, "SwitchHelper must install a SwitchNetDevice");

        RxCounter rx;
        hostDevices.Get(1)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx));

        Address addrB = hostDevices.Get(1)->GetAddress();

        // Block port 1 (egress toward host B).
        Ptr<SwitchPortQueueManager> pqm = sw->GetPortQueueManager(1);
        NS_TEST_ASSERT_MSG_NE(pqm, nullptr, "Port 1 queue manager must exist");
        pqm->SetPortState(SwitchPortQueueManager::PORT_BLOCKING);

        // Send a frame - it should be dropped because port 1 is BLOCKING.
        Simulator::Schedule(MicroSeconds(1), [&hostDevices, addrB]() {
            hostDevices.Get(0)->Send(Create<Packet>(128), addrB, 0x0800);
        });

        Simulator::Stop(MilliSeconds(1));
        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(rx.count,
                              0,
                              "No frames must reach host B while egress port is BLOCKING");

        // Now restore FORWARDING and resend.
        pqm->SetPortState(SwitchPortQueueManager::PORT_FORWARDING);

        Simulator::Schedule(MicroSeconds(1), [&hostDevices, addrB]() {
            hostDevices.Get(0)->Send(Create<Packet>(128), addrB, 0x0800);
        });

        Simulator::Stop(MilliSeconds(2));
        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(rx.count, 1, "Frame must arrive at host B once port is FORWARDING");

        Simulator::Destroy();
    }
};

// ===========================================================================
// SwitchMacAgingTest
// ===========================================================================
class SwitchMacAgingTest : public TestCase
{
  public:
    SwitchMacAgingTest()
        : TestCase("MacLearningTable: aged-out entries trigger re-flooding; "
                   "Learn trace fires")
    {
    }

    void DoRun() override
    {
        NodeContainer hosts;
        hosts.Create(2);
        Ptr<Node> switchNode = CreateObject<Node>();

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

        NetDeviceContainer switchPorts;
        NetDeviceContainer hostDevices;
        for (uint32_t i = 0; i < 2; ++i)
        {
            NetDeviceContainer link = eth.Install(hosts.Get(i), switchNode);
            hostDevices.Add(link.Get(0));
            switchPorts.Add(link.Get(1));
        }

        SwitchHelper helper;
        helper.SetDefaultQueueType("ns3::SwitchSingleQueuePort");
        NetDeviceContainer switchDevices = helper.Install(switchNode, switchPorts);
        Ptr<SwitchNetDevice> sw = switchDevices.Get(0)->GetObject<SwitchNetDevice>();

        // Set a very short aging timeout so we can expire entries quickly in
        // simulation.
        Ptr<MacLearningTable> table = sw->GetMacLearningTable();
        table->SetAgingTimeout(MilliSeconds(10)); // 10 ms

        // Wire the Learn trace.
        LearnCounter learned;
        table->TraceConnectWithoutContext("Learn", MakeCallback(&LearnCounter::Record, &learned));

        FloodCounter flood;
        sw->TraceConnectWithoutContext("Flood", MakeCallback(&FloodCounter::Record, &flood));

        Address addrA = hostDevices.Get(0)->GetAddress();
        Address addrB = hostDevices.Get(1)->GetAddress();

        // t=1ms: A->B  (A's MAC learned; B unknown -> flood)
        Simulator::Schedule(MilliSeconds(1), [&hostDevices, addrB]() {
            hostDevices.Get(0)->Send(Create<Packet>(64), addrB, 0x0800);
        });

        // t=2ms: B->A  (B learned, A known -> unicast)
        Simulator::Schedule(MilliSeconds(2), [&hostDevices, addrA]() {
            hostDevices.Get(1)->Send(Create<Packet>(64), addrA, 0x0800);
        });

        // t=20ms: A->B again, after A's entry has aged out (timeout=10ms).
        //         A's MAC is re-learned on the first frame; B is unknown again ->
        //         flood again.
        Simulator::Schedule(MilliSeconds(20), [&hostDevices, addrB]() {
            hostDevices.Get(0)->Send(Create<Packet>(64), addrB, 0x0800);
        });

        Simulator::Stop(MilliSeconds(30));
        Simulator::Run();

        // Two Learn events: once at t=1ms, once at t=20ms (re-learn after aging).
        NS_TEST_ASSERT_MSG_EQ(learned.count,
                              3,
                              "Three Learn traces expected: A at t=1ms, B at "
                              "t=2ms, A again at t=20ms");

        // Two floods: one for B at t=1ms (unknown), one for B at t=20ms (A's entry
        // expired).
        NS_TEST_ASSERT_MSG_EQ(flood.count,
                              2,
                              "Two floods expected: initial unknown unicast, and "
                              "re-flood after aging");

        Simulator::Destroy();
    }
};

// ===========================================================================
// SwitchQueueOverflowTest
// ===========================================================================
class SwitchQueueOverflowTest : public TestCase
{
  public:
    SwitchQueueOverflowTest()
        : TestCase("SwitchPortQueueManager: frames dropped when egress queue is "
                   "full")
    {
    }

    void DoRun() override
    {
        NodeContainer hosts;
        hosts.Create(2);
        Ptr<Node> switchNode = CreateObject<Node>();

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

        NetDeviceContainer switchPorts;
        NetDeviceContainer hostDevices;
        for (uint32_t i = 0; i < 2; ++i)
        {
            NetDeviceContainer link = eth.Install(hosts.Get(i), switchNode);
            hostDevices.Add(link.Get(0));
            switchPorts.Add(link.Get(1));
        }

        // Single-queue port with MaxQueueSize=2 to provoke drop easily.
        SwitchHelper helper;
        helper.SetDefaultQueueType("ns3::SwitchSingleQueuePort");
        NetDeviceContainer switchDevices = helper.Install(switchNode, switchPorts);
        Ptr<SwitchNetDevice> sw = switchDevices.Get(0)->GetObject<SwitchNetDevice>();
        Ptr<SwitchSingleQueuePort> pqm;
        for (uint32_t i = 0; i < sw->GetNPorts(); ++i)
        {
            Ptr<SwitchSingleQueuePort> portQm =
                DynamicCast<SwitchSingleQueuePort>(sw->GetPortQueueManager(i));
            NS_TEST_ASSERT_MSG_NE(portQm,
                                  nullptr,
                                  "Port queue manager must be SwitchSingleQueuePort");
            portQm->SetMaxQueueSize(2);
            if (i == 1)
            {
                pqm = portQm;
            }
        }
        NS_TEST_ASSERT_MSG_NE(pqm, nullptr, "Egress queue manager must be set");

        Mac48Address src = Mac48Address::ConvertFrom(hostDevices.Get(0)->GetAddress());
        Mac48Address dst = Mac48Address::ConvertFrom(hostDevices.Get(1)->GetAddress());

        Ptr<Packet> p1 = Create<Packet>(1400);
        Ptr<Packet> p2 = Create<Packet>(1400);
        Ptr<Packet> p3 = Create<Packet>(1400);

        bool ok1 = pqm->Enqueue(p1, src, dst, 0x0800, 0);
        bool ok2 = pqm->Enqueue(p2, src, dst, 0x0800, 0);
        bool ok3 = pqm->Enqueue(p3, src, dst, 0x0800, 0);

        NS_TEST_ASSERT_MSG_EQ(ok1, true, "First enqueue should succeed");
        NS_TEST_ASSERT_MSG_EQ(ok2, true, "Second enqueue should succeed");
        NS_TEST_ASSERT_MSG_EQ(ok3, false, "Third enqueue should be dropped");

        Simulator::Destroy();
    }
};

// ===========================================================================
// SwitchSchedulerSelectionTest
// ===========================================================================
class SwitchSchedulerSelectionTest : public TestCase
{
  public:
    SwitchSchedulerSelectionTest()
        : TestCase("SwitchHelper: WRR scheduler installs without error")
    {
    }

    void DoRun() override
    {
        // Test that SwitchHelper correctly wires WRR scheduler.
        // We just verify the topology builds without crashes and GetChannel() is
        // valid.
        NodeContainer hosts;
        hosts.Create(2);
        Ptr<Node> switchNode = CreateObject<Node>();

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("100Mbps"));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));

        NetDeviceContainer switchPorts;
        for (uint32_t i = 0; i < 2; ++i)
        {
            NetDeviceContainer link = eth.Install(hosts.Get(i), switchNode);
            switchPorts.Add(link.Get(1));
        }

        SwitchHelper helper;
        helper.SetDefaultQueueType("ns3::SwitchMultiQueuePort");
        helper.SetScheduler("ns3::WrrScheduler",
                            "NumQueues",
                            UintegerValue(4),
                            "Weights",
                            StringValue("1 2 3 4"));
        NetDeviceContainer devs = helper.Install(switchNode, switchPorts);
        Ptr<SwitchNetDevice> wrrSw = devs.Get(0)->GetObject<SwitchNetDevice>();

        NS_TEST_ASSERT_MSG_NE(wrrSw, nullptr, "WRR switch must install successfully");
        NS_TEST_ASSERT_MSG_NE(wrrSw->GetChannel(),
                              nullptr,
                              "WRR switch GetChannel() must be non-null");

        Simulator::Destroy();
    }
};

// ===========================================================================
// WrrSchedulerOrderingTest
// ===========================================================================
class WrrSchedulerOrderingTest : public TestCase
{
  public:
    WrrSchedulerOrderingTest()
        : TestCase("WrrScheduler: higher weight queue is served more often")
    {
    }

    void DoRun() override
    {
        Ptr<WrrScheduler> sched = CreateObject<WrrScheduler>();
        sched->SetAttribute("NumQueues", UintegerValue(2));
        sched->SetAttribute("Weights", StringValue("1 3"));

        std::vector<uint32_t> sizes = {10, 10};
        uint32_t counts[2] = {0, 0};

        for (uint32_t i = 0; i < 8; ++i)
        {
            uint32_t q = sched->SelectNextQueue(sizes);
            NS_TEST_ASSERT_MSG_NE(q, UINT32_MAX, "Scheduler must select a queue when sizes > 0");
            counts[q]++;
        }

        NS_TEST_ASSERT_MSG_GT(counts[1],
                              counts[0],
                              "Queue 1 should be served more often than queue 0");
    }
};

// ===========================================================================
// Test Suite Registration
// ===========================================================================

class SwitchTestSuite : public TestSuite
{
  public:
    SwitchTestSuite()
        : TestSuite("switched-ethernet", Type::UNIT)
    {
        AddTestCase(new SwitchLearningIntegrationTest, TestCase::Duration::QUICK);
        AddTestCase(new SwitchPortStateTest, TestCase::Duration::QUICK);
        AddTestCase(new SwitchMacAgingTest, TestCase::Duration::QUICK);
        AddTestCase(new SwitchQueueOverflowTest, TestCase::Duration::QUICK);
        AddTestCase(new SwitchSchedulerSelectionTest, TestCase::Duration::QUICK);
        AddTestCase(new WrrSchedulerOrderingTest, TestCase::Duration::QUICK);
    }
};

static SwitchTestSuite g_switchTestSuite;
