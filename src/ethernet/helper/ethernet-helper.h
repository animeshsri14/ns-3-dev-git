/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#ifndef ETHERNET_HELPER_H
#define ETHERNET_HELPER_H

#include "ns3/ethernet-channel.h"
#include "ns3/ethernet-net-device.h"
#include "ns3/net-device-container.h"
#include "ns3/node-container.h"
#include "ns3/object-factory.h"
#include "ns3/queue.h"
#include "ns3/trace-helper.h"

#include <string>

namespace ns3
{

/**
 * @ingroup ethernet
 * @brief Build a set of EthernetNetDevice objects and an EthernetChannel
 *
 * Modeled after CsmaHelper.  Typical use:
 * @code
 *   EthernetHelper eth;
 *   eth.SetChannelAttribute("DataRate", StringValue("10Gbps"));
 *   eth.SetChannelAttribute("Delay", TimeValue(NanoSeconds(500)));
 *   NetDeviceContainer devs = eth.Install(nodes);
 * @endcode
 */
class EthernetHelper : public PcapHelperForDevice, public AsciiTraceHelperForDevice
{
  public:
    /**
     * Construct an EthernetHelper with default settings:
     *  - Channel DataRate  = 1 Gbps
     *  - Channel Delay     = 0 ns
     *  - Device DuplexMode = FULL_DUPLEX
     *  - Queue             = DropTailQueue<Packet>
     */
    EthernetHelper();
    ~EthernetHelper() override = default;

    // Attribute setters

    /**
     * Set an attribute on each EthernetNetDevice that will be created.
     * @param n1  attribute name
     * @param v1  attribute value
     */
    void SetDeviceAttribute(const std::string& n1, const AttributeValue& v1);

    /**
     * Set an attribute on the shared EthernetChannel.
     * @param n1  attribute name
     * @param v1  attribute value
     */
    void SetChannelAttribute(const std::string& n1, const AttributeValue& v1);

    /**
     * Set the queue type (and optional attributes) used by each device.
     * Defaults to ns3::DropTailQueue<Packet>.
     *
     * @param type  fully-qualified TypeId name, e.g. "ns3::DropTailQueue<Packet>"
     * @param n1..v8  optional name/value attribute pairs
     */
    void SetQueue(const std::string& type,
                  const std::string& n1 = "",
                  const AttributeValue& v1 = EmptyAttributeValue(),
                  const std::string& n2 = "",
                  const AttributeValue& v2 = EmptyAttributeValue(),
                  const std::string& n3 = "",
                  const AttributeValue& v3 = EmptyAttributeValue(),
                  const std::string& n4 = "",
                  const AttributeValue& v4 = EmptyAttributeValue());

    /**
     * Set an error model on each device's receive path.
     * @param em  pointer to an ErrorModel (or nullptr to clear)
     */
    void SetDeviceErrorModel(Ptr<ErrorModel> em);

    // Install

    /**
     * @brief Install EthernetNetDevice on every node in @p c,
     *        all sharing one EthernetChannel.
     *
     * @param c  NodeContainer of nodes to connect
     * @return   NetDeviceContainer with one device per node
     */
    NetDeviceContainer Install(const NodeContainer& c) const;

    /**
     * @brief Install two EthernetNetDevices on a point-to-point-like
     *        pair of nodes @p a and @p b.
     */
    NetDeviceContainer Install(Ptr<Node> a, Ptr<Node> b) const;

    // PCAP / ASCII tracing  (PcapHelperForDevice / AsciiTraceHelperForDevice)

    /**
     * Enable pcap output on the indicated net device.
     * @param prefix  file name prefix
     * @param nd      device to trace
     * @param promiscuous  capture in promiscuous mode?
     * @param explicitFilename  use @p prefix as the exact filename?
     */
    void EnablePcapInternal(std::string prefix,
                            Ptr<NetDevice> nd,
                            bool promiscuous,
                            bool explicitFilename) override;

    /**
     * Enable ASCII tracing on the indicated net device.
     */
    void EnableAsciiInternal(Ptr<OutputStreamWrapper> stream,
                             std::string prefix,
                             Ptr<NetDevice> nd,
                             bool explicitFilename) override;

  private:
    /**
     * Create and configure a single EthernetNetDevice (without attaching
     * it to a channel).
     */
    Ptr<EthernetNetDevice> InstallPriv(Ptr<Node> node) const;

    ObjectFactory m_queueFactory;   //!< factory for per-device TX queues
    ObjectFactory m_deviceFactory;  //!< factory for EthernetNetDevice
    ObjectFactory m_channelFactory; //!< factory for EthernetChannel
    Ptr<ErrorModel> m_errorModel;   //!< optional receive error model
};

} // namespace ns3

#endif /* ETHERNET_HELPER_H */
