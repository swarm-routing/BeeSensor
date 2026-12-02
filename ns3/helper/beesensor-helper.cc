// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
#include "beesensor-helper.h"

#include "ns3/boolean.h"
#include "ns3/node.h"

namespace ns3 {

BeeSensorHelper::BeeSensorHelper() : SwarmRoutingHelper("ns3::beesensor::RoutingProtocol") {}

BeeSensorHelper* BeeSensorHelper::Copy() const {
    return new BeeSensorHelper(*this);
}

void BeeSensorHelper::SetSinks(const NodeContainer& sinks) {
    for (auto it = sinks.Begin(); it != sinks.End(); ++it) {
        m_sinks.insert((*it)->GetId());
    }
}

Ptr<Ipv4RoutingProtocol> BeeSensorHelper::Create(Ptr<Node> node) const {
    Ptr<Ipv4RoutingProtocol> p = SwarmRoutingHelper::Create(node);
    if (m_sinks.contains(node->GetId())) {
        p->SetAttribute("Sink", BooleanValue(true));
    }
    return p;
}

}  // namespace ns3
