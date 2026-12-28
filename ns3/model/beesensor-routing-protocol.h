// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// BeeSensor's ns-3 adapter: an ns3::SwarmRoutingBase that hosts one
// core::Router (core/beesensor-router.h) per node and carries out its
// decisions (golden rule 11). It only converts: the core's messages to and
// from packets (beesensor-header.h), IPv4 addresses to core addresses, and the
// router's decisions into SwarmRoutingBase's sends. Time, randomness, timers
// and the battery are swarm-core's ports over ns-3 (Simulator::Now, a stream
// AssignStreams pins, Simulator::Schedule, the node's EnergyMetricHook through
// the base's Energy() port, swarm-core's IEnergy), so a fixed seed gives
// byte-identical runs (org rule 5). Written fresh on swarm-core (golden
// rule 12).
//
// What the core decides, the adapter does:
//  - an event: a data packet this node originates. RouteOutput sends it
//    through the loopback first (SelectNextHop names no hop), so RouteInput
//    gets it whole, transport header on. core::Router::onEvent decides:
//    Unicast puts the core's DataHeader in front of the IP payload and sends
//    it to the path's first hop (a forager); Broadcast sends a forward scout
//    whose payload is the event (its IP header, then its IP payload); Queue
//    holds it in the base's deferred queue, and the core's RouteReady offers
//    every held event to onEvent again; Drop drops it.
//  - a forager in transit: core::Router::onData names the next hop, or
//    Deliver at the sink, where the header comes off and the packet goes up.
//  - a forward scout: rebroadcast with its payload, after a jitter in
//    [0, BroadcastJitter] (every scout broadcast waits one; docs/fidelity.md,
//    Parameters: forward-scout broadcast jitter); at a sink the first copy
//    of a generation delivers the event it carries (through the stack's local
//    delivery, so the transport and FlowMonitor see it as any delivery).
//    A retry scout the core sends on its own timer carries none.
//  - backward scouts and swarms: one-hop unicast control (Execute).
// A node is a sink when its Sink attribute is set (BeeSensorHelper::SetSinks).
#ifndef BEESENSOR_ROUTING_PROTOCOL_H
#define BEESENSOR_ROUTING_PROTOCOL_H

#include "ns3/ipv4-l3-protocol.h"
#include "ns3/swarm-ns3-ports.h"
#include "ns3/swarm-routing-base.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <utility>

// core/'s types, declared only: ns-3 installs this header, not core/'s.
namespace beesensor::core {
class Router;
struct DataHeader;
}  // namespace beesensor::core

namespace ns3 {
namespace beesensor {

/// BeeSensor's simulator-free core (core/), from inside ns3::beesensor.
namespace core = ::beesensor::core;

class RoutingProtocol : public SwarmRoutingBase {
public:
    /// UDP port of BeeSensor's control messages.
    static constexpr uint16_t kBeeSensorPort = 5547;

    static TypeId GetTypeId();
    RoutingProtocol();
    ~RoutingProtocol() override;

    /// Whether this node is a sink (attribute Sink).
    bool IsSink() const { return m_sink; }
    /// The source's live paths (core::Router::paths); 0 before DoInitialize.
    uint32_t Paths() const;
    /// True while this node's forward scout is out.
    bool Searching() const;
    /// Transit foragers this node took as their sink (ScoutSuppression).
    uint32_t TransitReceived() const { return m_transitReceived; }
    /// The battery as the core reads it (swarm-core's IEnergy over the node's
    /// EnergyMetricHook, or the reader SetEnergyReader gave): the residual
    /// fraction, NaN with no energy source.
    double ResidualEnergyFraction() const { return m_energy.residualEnergyFraction(); }
    /// The battery the core reads, from `reader` (the residual fraction, NaN
    /// for none) instead of the node's EnergyMetricHook; an empty reader goes
    /// back to the hook. For a harness that accounts energy itself and
    /// installs no ns-3 EnergySource (routing-bench, #95).
    void SetEnergyReader(std::function<double()> reader) { m_energyReader = std::move(reader); }

    bool RouteInput(Ptr<const Packet> p, const Ipv4Header& header, Ptr<const NetDevice> idev,
                    const UnicastForwardCallback& ucb, const MulticastForwardCallback& mcb,
                    const LocalDeliverCallback& lcb, const ErrorCallback& ecb) override;
    void SetIpv4(Ptr<Ipv4> ipv4) override;

protected:
    void DoInitialize() override;
    void DoDispose() override;

    uint16_t ControlPort() const override { return kBeeSensorPort; }
    Ipv4Address SelectNextHop(Ipv4Address dst, Ipv4Address src, Ipv4Address prev,
                              Ptr<const Packet> p) override;
    void StartDiscovery(Ipv4Address dst) override;
    void RecvControl(Ptr<Packet> p, Ipv4Address from, Ipv4Address receiver) override;
    // Lifecycle (#43 in swarm-adapter-ns3): a node going down drops its
    // router; one coming back up starts a fresh one.
    void DoNodeShutdown() override;
    void DoNodeCrash() override;
    void DoNodeStart() override;

private:
    void CreateRouter();
    void DropRouter();
    /// Whether `router`, taken before a call that reports or drops, is still
    /// the node's: a trace sink may have taken the node down in it, and then
    /// nothing the call decided is carried out (the pointer is not reused, as
    /// DropRouter keeps the router until the event is over).
    bool Current(const core::Router* router) const { return m_router.get() == router; }
    /// The largest event that still fits one frame on every interface, in a
    /// forward scout (the larger of the two wrappings).
    uint32_t MaxEventSize() const;
    /// The smallest MTU of the node's interfaces (loopback aside).
    uint32_t MinMtu() const;
    /// Whether an IP payload of `ipPayload` bytes leaves in one frame on
    /// every interface: a relay with a smaller MTU than the source refuses to
    /// forward a forager or rebroadcast a scout that IP would fragment.
    bool FitsOneFrame(uint32_t ipPayload) const;
    /// The core's energy port: the reader SetEnergyReader gave, else the
    /// base's Energy(), read on every call, so an EnergyMetricHook installed
    /// after the protocol is still seen.
    class EnergyPort : public swarm::core::IEnergy {
    public:
        explicit EnergyPort(const RoutingProtocol& owner) : m_owner(owner) {}
        double residualEnergyFraction() const override;

    private:
        const RoutingProtocol& m_owner;
    };

    /// What became of an event.
    enum class Outcome : uint8_t {
        Sent,    ///< on a forager, or in a forward scout
        Queued,  ///< the caller holds it in the deferred queue
        Dropped,
    };
    /// One event (an own data packet, `header` its IP header with the TTL
    /// RouteOutput gave it) handed to core::Router::onEvent, and the decision
    /// carried out. `transit`: a neighbour's event a transit forager brought,
    /// handed to onTransitEvent instead (it never leaves on a beacon).
    Outcome Originate(Ptr<const Packet> p, const Ipv4Header& header,
                      const UnicastForwardCallback& ucb, const ErrorCallback& ecb,
                      bool transit = false);
    /// The deferred queue's hold class of a held transit event, so Resume
    /// offers it to onTransitEvent; own events are class 0.
    static constexpr uint8_t kTransitHoldClass = 1;
    /// The core's RouteReady: every held event offered to onEvent again.
    void Resume();
    /// Sends `payload` (an IP payload) behind data header `h` to `next`.
    void SendForager(Ptr<const Packet> payload, const Ipv4Header& header, const core::DataHeader& h,
                     Ipv4Address next, const UnicastForwardCallback& ucb);
    static void DropData(Ptr<const Packet> payload, const Ipv4Header& header,
                         const ErrorCallback& ecb);
    /// Broadcasts forward scout `p` after a jitter in [0, BroadcastJitter].
    void Broadcast(Ptr<Packet> p);
    /// Delivers the event a forward scout carried (its IP header, then its IP
    /// payload) at this sink, received on the interface of `receiver`.
    void DeliverScoutEvent(Ptr<const Packet> event, Ipv4Address receiver);
    /// True when `dst` is the subnet-directed broadcast of one of the node's
    /// interfaces (Ipv4Address::IsBroadcast knows 255.255.255.255 only).
    bool SubnetBroadcast(Ipv4Address dst) const;

    /// The core's clock port: the base's Clock() is const and the router
    /// takes a mutable reference; SwarmClock is stateless, so both read alike.
    SwarmClock m_clock;
    EnergyPort m_energy{*this};
    std::function<double()> m_energyReader;  ///< SetEnergyReader's; empty: Energy()
    bool m_sink = false;                     ///< attribute Sink, read at DoInitialize
    Time m_broadcastJitter;                  ///< attribute BroadcastJitter
    bool m_pathRemovalByDance = false;       ///< attribute PathRemovalByDance, read at start
    bool m_scoutSuppression = false;         ///< attribute ScoutSuppression, read at start
    uint32_t m_transitReceived = 0;          ///< TransitReceived()
    Ptr<Ipv4L3Protocol> m_l3;
    /// The stack's local delivery (Ipv4L3Protocol::LocalDeliver, which is not
    /// public), as RouteInput last received it.
    LocalDeliverCallback m_lcb;
    /// The router of this life (null while down), with its own timers: what it
    /// still schedules after it was dropped goes when it does.
    std::unique_ptr<SwarmTimerScheduler> m_routerTimers;
    std::unique_ptr<core::Router> m_router;
    /// Destinations with events in the deferred queue: at most one per
    /// address the node's applications send to (golden rule 7: the queue's
    /// own cap bounds what each holds).
    std::set<Ipv4Address> m_deferred;
};

}  // namespace beesensor
}  // namespace ns3

#endif  // BEESENSOR_ROUTING_PROTOCOL_H
