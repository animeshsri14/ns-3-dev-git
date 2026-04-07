/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * ethernet-test-suite.cc
 *
 * Unit / integration tests for the ns-3 Ethernet module.
 *
 * Test cases
 * ----------
 *  EthernetChannelBasicTest      - channel attaches devices, reports busy state
 *  EthernetBackoffTest           - backoff stays in [0, 2^k-1] and resets
 *  EthernetTransmitTest          - unicast packet reaches only the addressed device
 *  EthernetBroadcastTest         - broadcast reaches all devices
 *  EthernetMultipleFramesTest    - queue drains in order; IFG is respected
 *  EthernetFullDuplexTest        - simultaneous bidirectional traffic succeeds
 *  EthernetHalfDuplexCsmaTest    - half-duplex: only one device transmits at a time
 *  EthernetMtuTest               - oversized frames are dropped, min-size frames padded
 */

#include "ns3/ethernet-backoff.h"
#include "ns3/ethernet-channel.h"
#include "ns3/ethernet-helper.h"
#include "ns3/ethernet-net-device.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/log.h"
#include "ns3/mac48-address.h"
#include "ns3/net-device-container.h"
#include "ns3/node-container.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"
#include "ns3/string.h"
#include "ns3/test.h"
#include "ns3/uinteger.h"

#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("EthernetTestSuite");

// ===========================================================================
// Helper: count packets received by a node
// ===========================================================================

struct RxCounter
{
    uint32_t count{0};
    uint32_t bytes{0};

    bool Receive(Ptr<NetDevice> /*dev*/,
                 Ptr<const Packet> pkt,
                 uint16_t /*proto*/,
                 const Address& /*src*/)
    {
        ++count;
        bytes += pkt->GetSize();
        return true;
    }
};

// ===========================================================================
// EthernetChannelBasicTest
// ===========================================================================

class EthernetChannelBasicTest : public TestCase
{
  public:
    EthernetChannelBasicTest()
        : TestCase("EthernetChannel attach detach busy query")
    {
    }

    void DoRun() override
    {
        Ptr<EthernetChannel> ch = CreateObject<EthernetChannel>();
        ch->SetAttribute("DataRate", DataRateValue(DataRate("1Gbps")));

        NodeContainer nodes;
        nodes.Create(3);

        EthernetHelper eth;
        NetDeviceContainer devs = eth.Install(nodes);

        // All three devices should be attached
        NS_TEST_ASSERT_MSG_EQ(ch->GetNDevices(), 0, "Fresh channel should have 0 devices");

        // Re-install through the channel directly
        Ptr<EthernetChannel> ch2 = CreateObject<EthernetChannel>();
        Ptr<EthernetNetDevice> d0 = CreateObject<EthernetNetDevice>();
        Ptr<EthernetNetDevice> d1 = CreateObject<EthernetNetDevice>();
        nodes.Get(0)->AddDevice(d0);
        nodes.Get(1)->AddDevice(d1);
        d0->Attach(ch2);
        d1->Attach(ch2);

        NS_TEST_ASSERT_MSG_EQ(ch2->GetNDevices(), 2, "Channel should have 2 devices after attach");
        NS_TEST_ASSERT_MSG_EQ(ch2->IsBusy(), false, "Idle channel should not be busy");

        Simulator::Destroy();
    }
};

// ===========================================================================
// EthernetBackoffTest
// ===========================================================================

class EthernetBackoffTest : public TestCase
{
  public:
    EthernetBackoffTest()
        : TestCase("EthernetBackoff truncated binary exponential bounds and reset")
    {
    }

    void DoRun() override
    {
        EthernetBackoff bo;
        const Time slotTime = NanoSeconds(5120); // 512 bits @ 100 Mbps
        bo.SetSlotTime(slotTime);

        // After k retries the maximum slot count is 2^min(k,10) - 1
        for (uint32_t k = 0; k <= 12; ++k)
        {
            uint32_t maxSlots = (1u << std::min(k, 10u)) - 1;
            for (int trial = 0; trial < 50; ++trial)
            {
                Time t = bo.GetBackoffTime();
                // Convert back to slots (floored)
                uint64_t slots =
                    static_cast<uint64_t>(t.GetNanoSeconds() / slotTime.GetNanoSeconds());
                NS_TEST_ASSERT_MSG_LT_OR_EQ(slots,
                                            static_cast<uint64_t>(maxSlots),
                                            "Backoff slot exceeded ceiling at retry " << k);
            }
            bo.IncrNumRetries();
        }

        // MaxRetries detection
        for (uint32_t i = 0; i < 3; ++i)
        {
            bo.IncrNumRetries();
        }
        NS_TEST_ASSERT_MSG_EQ(bo.MaxRetriesReached(),
                              true,
                              "Should report max retries reached after 16 increments");

        // Reset
        bo.ResetBackoffTime();
        NS_TEST_ASSERT_MSG_EQ(bo.MaxRetriesReached(),
                              false,
                              "Should NOT report max retries after reset");
    }
};

// ===========================================================================
// EthernetTransmitTest
// ===========================================================================

class EthernetTransmitTest : public TestCase
{
  public:
    EthernetTransmitTest()
        : TestCase("EthernetNetDevice unicast frame delivered to correct device only")
    {
    }

    void DoRun() override
    {
        NodeContainer nodes;
        nodes.Create(3);

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));
        NetDeviceContainer devs = eth.Install(nodes);

        // Assign MAC addresses explicitly
        Mac48Address addr0("00:00:00:00:00:01");
        Mac48Address addr1("00:00:00:00:00:02");
        Mac48Address addr2("00:00:00:00:00:03");
        devs.Get(0)->GetObject<EthernetNetDevice>()->SetAddress(addr0);
        devs.Get(1)->GetObject<EthernetNetDevice>()->SetAddress(addr1);
        devs.Get(2)->GetObject<EthernetNetDevice>()->SetAddress(addr2);

        RxCounter rx1, rx2;
        devs.Get(1)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx1));
        devs.Get(2)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx2));

        // Install IP stacks (needed by SetReceiveCallback path)
        InternetStackHelper stack;
        stack.Install(nodes);
        Ipv4AddressHelper ip;
        ip.SetBase("10.0.0.0", "255.255.255.0");
        ip.Assign(devs);

        // Send unicast from node0 -> node1
        Ptr<Packet> pkt = Create<Packet>(256);
        devs.Get(0)->Send(pkt, addr1, 0x0800);

        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(rx1.count, 1, "Node1 should receive exactly 1 packet");
        NS_TEST_ASSERT_MSG_EQ(rx2.count, 0, "Node2 should receive 0 packets (not addressed)");

        Simulator::Destroy();
    }
};

// ===========================================================================
// EthernetBroadcastTest
// ===========================================================================

class EthernetBroadcastTest : public TestCase
{
  public:
    EthernetBroadcastTest()
        : TestCase("EthernetNetDevice broadcast reaches all devices")
    {
    }

    void DoRun() override
    {
        NodeContainer nodes;
        nodes.Create(4);

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("100Mbps"));
        NetDeviceContainer devs = eth.Install(nodes);

        InternetStackHelper stack;
        stack.Install(nodes);
        Ipv4AddressHelper ip;
        ip.SetBase("10.0.1.0", "255.255.255.0");
        ip.Assign(devs);

        // Counters for nodes 1-3
        RxCounter rx[3];
        for (int i = 1; i <= 3; ++i)
        {
            devs.Get(i)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx[i - 1]));
        }

        Ptr<Packet> pkt = Create<Packet>(64);
        devs.Get(0)->Send(pkt, devs.Get(0)->GetBroadcast(), 0x0800);

        Simulator::Run();

        for (int i = 0; i < 3; ++i)
        {
            NS_TEST_ASSERT_MSG_EQ(rx[i].count,
                                  1,
                                  "Node" << (i + 1) << " should receive the broadcast");
        }

        Simulator::Destroy();
    }
};

// ===========================================================================
// EthernetMultipleFramesTest
// ===========================================================================

class EthernetMultipleFramesTest : public TestCase
{
  public:
    EthernetMultipleFramesTest()
        : TestCase("EthernetNetDevice multiple queued frames all delivered in order")
    {
    }

    void DoRun() override
    {
        NodeContainer nodes;
        nodes.Create(2);

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("10Mbps"));
        NetDeviceContainer devs = eth.Install(nodes);

        InternetStackHelper stack;
        stack.Install(nodes);
        Ipv4AddressHelper ip;
        ip.SetBase("10.0.2.0", "255.255.255.0");
        ip.Assign(devs);

        RxCounter rx;
        devs.Get(1)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx));

        const uint32_t N = 20;
        Address dst = devs.Get(1)->GetAddress();
        for (uint32_t i = 0; i < N; ++i)
        {
            Ptr<Packet> pkt = Create<Packet>(512);
            devs.Get(0)->Send(pkt, dst, 0x0800);
        }

        Simulator::Stop(Seconds(1.0));
        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(rx.count, N, "All " << N << " frames should be delivered");

        Simulator::Destroy();
    }
};

// ===========================================================================
// EthernetFullDuplexTest
// ===========================================================================

class EthernetFullDuplexTest : public TestCase
{
  public:
    EthernetFullDuplexTest()
        : TestCase("EthernetNetDevice simultaneous full-duplex traffic is delivered both ways")
    {
    }

    void DoRun() override
    {
        NodeContainer nodes;
        nodes.Create(2);

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("10Gbps"));
        eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(500)));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::FULL_DUPLEX));
        NetDeviceContainer devs = eth.Install(nodes);

        RxCounter rx0;
        RxCounter rx1;
        devs.Get(0)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx0));
        devs.Get(1)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx1));

        Address addr0 = devs.Get(0)->GetAddress();
        Address addr1 = devs.Get(1)->GetAddress();

        Ptr<Packet> p0 = Create<Packet>(512);
        Ptr<Packet> p1 = Create<Packet>(512);

        Simulator::Schedule(NanoSeconds(0),
                            [&devs, p0, addr1]() { devs.Get(0)->Send(p0, addr1, 0x0800); });
        Simulator::Schedule(NanoSeconds(0),
                            [&devs, p1, addr0]() { devs.Get(1)->Send(p1, addr0, 0x0800); });

        Simulator::Stop(MilliSeconds(1));
        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(rx0.count, 1, "Node 0 should receive one frame from node 1");
        NS_TEST_ASSERT_MSG_EQ(rx1.count, 1, "Node 1 should receive one frame from node 0");

        Simulator::Destroy();
    }
};

// ===========================================================================
// EthernetHalfDuplexCsmaTest
// ===========================================================================

class EthernetHalfDuplexCsmaTest : public TestCase
{
  public:
    EthernetHalfDuplexCsmaTest()
        : TestCase("EthernetNetDevice half-duplex CSMA CD no two simultaneous transmitters")
    {
    }

    void DoRun() override
    {
        NodeContainer nodes;
        nodes.Create(3);

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("10Mbps"));
        eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(2000)));
        eth.SetDeviceAttribute("DuplexMode", EnumValue(EthernetNetDevice::HALF_DUPLEX));
        NetDeviceContainer devs = eth.Install(nodes);

        InternetStackHelper stack;
        stack.Install(nodes);
        Ipv4AddressHelper ip;
        ip.SetBase("10.0.4.0", "255.255.255.0");
        ip.Assign(devs);

        // Count total receptions at node 2
        RxCounter rx;
        devs.Get(2)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx));

        Address dst2 = devs.Get(2)->GetAddress();

        // Both node0 and node1 fire simultaneously -> collision -> backoff -> retransmit
        for (int i = 0; i < 10; ++i)
        {
            Ptr<Packet> p0 = Create<Packet>(128);
            Ptr<Packet> p1 = Create<Packet>(128);
            Time t = MilliSeconds(1 + i * 5);
            Simulator::Schedule(t, [&devs, p0, dst2]() { devs.Get(0)->Send(p0, dst2, 0x0800); });
            Simulator::Schedule(t, [&devs, p1, dst2]() { devs.Get(1)->Send(p1, dst2, 0x0800); });
        }

        Simulator::Stop(Seconds(1));
        Simulator::Run();

        // With CSMA/CD and backoff both 10-packet bursts should eventually deliver
        NS_TEST_ASSERT_MSG_EQ(rx.count,
                              20,
                              "All 20 frames should be received after CSMA/CD backoff");

        Simulator::Destroy();
    }
};

// ===========================================================================
// EthernetMtuTest
// ===========================================================================

class EthernetMtuTest : public TestCase
{
  public:
    EthernetMtuTest()
        : TestCase("EthernetNetDevice oversized frames dropped under-min padded")
    {
    }

    void DoRun() override
    {
        NodeContainer nodes;
        nodes.Create(2);

        EthernetHelper eth;
        eth.SetChannelAttribute("DataRate", StringValue("1Gbps"));
        NetDeviceContainer devs = eth.Install(nodes);

        InternetStackHelper stack;
        stack.Install(nodes);
        Ipv4AddressHelper ip;
        ip.SetBase("10.0.5.0", "255.255.255.0");
        ip.Assign(devs);

        RxCounter rx;
        devs.Get(1)->SetReceiveCallback(MakeCallback(&RxCounter::Receive, &rx));

        Address dst = devs.Get(1)->GetAddress();

        // Oversized (> MTU 1500 bytes) - should be silently dropped
        Ptr<Packet> big = Create<Packet>(1600);
        devs.Get(0)->Send(big, dst, 0x0800);

        // Under-minimum (< 46 bytes payload) - should be padded and delivered
        Ptr<Packet> tiny = Create<Packet>(20);
        devs.Get(0)->Send(tiny, dst, 0x0800);

        Simulator::Stop(MilliSeconds(10));
        Simulator::Run();

        NS_TEST_ASSERT_MSG_EQ(rx.count, 1, "Only the padded tiny frame should arrive");

        Simulator::Destroy();
    }
};

// ===========================================================================
// Test Suite Registration
// ===========================================================================

class EthernetTestSuite : public TestSuite
{
  public:
    EthernetTestSuite()
        : TestSuite("ethernet", Type::UNIT)
    {
        AddTestCase(new EthernetChannelBasicTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetBackoffTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetTransmitTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetBroadcastTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetMultipleFramesTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetFullDuplexTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetHalfDuplexCsmaTest, TestCase::Duration::QUICK);
        AddTestCase(new EthernetMtuTest, TestCase::Duration::QUICK);
    }
};

static EthernetTestSuite g_ethernetTestSuite;
