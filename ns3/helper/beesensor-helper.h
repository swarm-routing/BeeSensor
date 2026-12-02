// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// Installs BeeSensor on nodes: swarm-core's SwarmRoutingHelper for
// ns3::beesensor::RoutingProtocol, so `Install` also adds the monitors that
// apply to each node (a WifiLinkMonitor; an EnergyMetricHook, the battery the
// core reads, where an energy source is installed). The sinks are named before
// the stack is installed; every other node is a source or a relay.
//
//   BeeSensorHelper bee;
//   bee.SetSinks(NodeContainer(nodes.Get(0)));
//   bee.Install(nodes);           // IPv4 stack + BeeSensor + monitors
//   ...energy sources, if any, then SwarmMonitorHelper().Install(nodes)...
//   ...assign addresses...
//   bee.AssignStreams(nodes, 0);  // before Simulator::Run
#ifndef BEESENSOR_HELPER_H
#define BEESENSOR_HELPER_H

#include "ns3/node-container.h"
#include "ns3/swarm-routing-helper.h"

#include <cstdint>
#include <set>

namespace ns3 {

class BeeSensorHelper : public SwarmRoutingHelper {
public:
    BeeSensorHelper();
    BeeSensorHelper* Copy() const override;
    /// Sets the Sink attribute on the protocol of each node created after
    /// this call that is in `sinks` (by node id).
    void SetSinks(const NodeContainer& sinks);
    Ptr<Ipv4RoutingProtocol> Create(Ptr<Node> node) const override;

private:
    std::set<uint32_t> m_sinks;  ///< node ids; at most the nodes given
};

}  // namespace ns3

#endif  // BEESENSOR_HELPER_H
