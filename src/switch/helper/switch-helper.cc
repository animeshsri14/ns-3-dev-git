/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Author: Animesh Srivastava<animeshsri.official@gmail.com>
 */

#include "switch-helper.h"

#include "ns3/log.h"
#include "ns3/names.h"
#include "ns3/node.h"
#include "ns3/pointer.h"
#include "ns3/string.h"
#include "ns3/switch-net-device.h"
#include "ns3/switch-port-queue-manager.h"
#include "ns3/switch-scheduler.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("SwitchHelper");

SwitchHelper::SwitchHelper()
    : m_hasScheduler(false)
{
    m_switchFactory.SetTypeId("ns3::SwitchNetDevice");
    m_portQueueFactory.SetTypeId("ns3::SwitchMultiQueuePort");
    m_schedulerFactory.SetTypeId("ns3::WrrScheduler");
}

void
SwitchHelper::SetDeviceAttribute(const std::string& name, const AttributeValue& value)
{
    m_switchFactory.Set(name, value);
}

void
SwitchHelper::SetDefaultQueueType(const std::string& type)
{
    m_portQueueFactory.SetTypeId(type);
    // Propagate to the SwitchNetDevice's DefaultQueueType attribute.
    m_switchFactory.Set("DefaultQueueType", StringValue(type));
}

NetDeviceContainer
SwitchHelper::Install(Ptr<Node> node, NetDeviceContainer ports)
{
    NS_LOG_FUNCTION(this << node);
    NS_ASSERT_MSG(node, "Node must not be null.");

    Ptr<SwitchNetDevice> sw = m_switchFactory.Create<SwitchNetDevice>();
    node->AddDevice(sw);

    for (auto it = ports.Begin(); it != ports.End(); ++it)
    {
        Ptr<NetDevice> portDev = *it;

        // Build a port queue manager.
        Ptr<SwitchPortQueueManager> pqm = m_portQueueFactory.Create<SwitchPortQueueManager>();

        // If the queue manager is a multi-queue port and we have a scheduler
        // configured, wire it in.
        if (m_hasScheduler)
        {
            Ptr<SwitchMultiQueuePort> mqp = DynamicCast<SwitchMultiQueuePort>(pqm);
            if (mqp)
            {
                Ptr<SwitchScheduler> sched = m_schedulerFactory.Create<SwitchScheduler>();
                mqp->SetScheduler(sched);
                NS_LOG_INFO("Port equipped with scheduler "
                            << sched->GetInstanceTypeId().GetName());
            }
        }

        sw->AddPort(portDev, pqm);
    }

    NetDeviceContainer result;
    result.Add(sw);
    return result;
}

NetDeviceContainer
SwitchHelper::Install(const std::string& nodeName, NetDeviceContainer ports)
{
    Ptr<Node> node = Names::Find<Node>(nodeName);
    NS_ASSERT_MSG(node, "Node '" << nodeName << "' not found.");
    return Install(node, ports);
}

} // namespace ns3
