/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */
#ifndef SWITCH_HELPER_H
#define SWITCH_HELPER_H

#include "ns3/net-device-container.h"
#include "ns3/node.h"
#include "ns3/object-factory.h"
#include "ns3/ptr.h"

#include <string>

namespace ns3
{

class SwitchPortQueueManager;

/**
 * @ingroup switched-ethernet
 * @brief Helper to install a SwitchNetDevice with a chosen scheduling policy.
 *
 * Basic usage (single-queue FIFO, mirrors BridgeHelper):
 * @code
 *   SwitchHelper sw;
 *   sw.Install(switchNode, portDevices);
 * @endcode
 *
 * Multi-queue with WRR:
 * @code
 *   SwitchHelper sw;
 *   sw.SetDefaultQueueType("ns3::SwitchMultiQueuePort");
 *   sw.SetScheduler("ns3::WrrScheduler",
 *                   "NumQueues", UintegerValue(4),
 *                   "Weights",   StringValue("8 4 2 1"));
 *   sw.Install(switchNode, portDevices);
 * @endcode
 *
 * Mid-simulation scheduler swap (to demonstrate policy effect):
 * @code
 *   Ptr<SwitchNetDevice> swDev = ...;
 *   Ptr<WrrScheduler> wrr = CreateObject<WrrScheduler>();
 *   Ptr<SwitchMultiQueuePort> mqPort = CreateObject<SwitchMultiQueuePort>();
 *   mqPort->SetScheduler(wrr);
 *   swDev->SetPortQueueManager(portIdx, mqPort);
 * @endcode
 */
class SwitchHelper
{
  public:
    /**
     * @brief Construct a SwitchHelper with the default multi-queue WRR policy.
     */
    SwitchHelper();

    /**
     * @brief Set an attribute on the SwitchNetDevice created by Install().
     * @param name  Attribute name.
     * @param value Attribute value.
     */
    void SetDeviceAttribute(const std::string& name, const AttributeValue& value);

    /**
     * @brief Select the per-port queue manager type for all new ports.
     *
     * Pass "ns3::SwitchSingleQueuePort" for FIFO or
     * "ns3::SwitchMultiQueuePort" (default) for scheduled multi-queue.
     *
     * @param type TypeId string of the SwitchPortQueueManager subclass.
     */
    void SetDefaultQueueType(const std::string& type);

    /**
     * @brief Configure the scheduler used by SwitchMultiQueuePort instances.
     *
     * This sets the "Scheduler" attribute on each SwitchMultiQueuePort
     * that Install() creates.  No-op if DefaultQueueType is
     * SwitchSingleQueuePort.
     *
     * @tparam Ts  Attribute name/value pairs.
     * @param type TypeId string of the SwitchScheduler subclass.
     * @param args Attribute name / AttributeValue pairs for the scheduler.
     */
    template <typename... Ts>
    void SetScheduler(const std::string& type, Ts&&... args);

    /**
     * @brief Install a SwitchNetDevice on @p node and attach @p ports to it.
     *
     * @param node  The node that will host the switch.
     * @param ports NetDeviceContainer of physical port devices to add.
     * @return A NetDeviceContainer holding the single SwitchNetDevice created.
     */
    NetDeviceContainer Install(Ptr<Node> node, NetDeviceContainer ports);

    /**
     * @brief Install a SwitchNetDevice on the named node.
     * @param nodeName Name registered via Names::Add().
     * @param ports    NetDeviceContainer of physical port devices.
     * @return A NetDeviceContainer holding the SwitchNetDevice created.
     */
    NetDeviceContainer Install(const std::string& nodeName, NetDeviceContainer ports);

  private:
    ObjectFactory m_switchFactory;    //!< Factory for SwitchNetDevice
    ObjectFactory m_portQueueFactory; //!< Factory for SwitchPortQueueManager
    ObjectFactory m_schedulerFactory; //!< Factory for SwitchScheduler
    bool m_hasScheduler;              //!< True if SetScheduler() has been called
};

// -- Template implementation --------------------------------------------------

template <typename... Ts>
void
SwitchHelper::SetScheduler(const std::string& type, Ts&&... args)
{
    m_schedulerFactory.SetTypeId(type);
    m_schedulerFactory.Set(std::forward<Ts>(args)...);
    m_hasScheduler = true;
}

} // namespace ns3

#endif /* SWITCH_HELPER_H */
