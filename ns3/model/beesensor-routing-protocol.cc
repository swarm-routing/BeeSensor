// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
#include "beesensor-routing-protocol.h"

#include "beesensor-header.h"
#include "beesensor-router.h"

#include "ns3/boolean.h"
#include "ns3/log.h"
#include "ns3/nstime.h"
#include "ns3/loopback-net-device.h"
#include "ns3/simulator.h"
#include "ns3/socket.h"
#include "ns3/udp-header.h"

#include <array>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

namespace ns3 {
namespace beesensor {

NS_LOG_COMPONENT_DEFINE("BeeSensorRoutingProtocol");
NS_OBJECT_ENSURE_REGISTERED(RoutingProtocol);

namespace {

constexpr uint8_t kUdpProtocol = 17;
using swarm::core::RouteAction;

// A forager starts with the core's version and kind bytes (02 04); a control
// datagram with its UDP ports. Read as a UDP source port, a forager's front is
// 0x0204, so the two never meet while the control port differs from it.
static_assert(RoutingProtocol::kBeeSensorPort !=
              ((core::kWireVersion << 8) | static_cast<uint8_t>(core::Kind::Data)));

Ptr<Packet> Encode(const core::Message& m) {
    return MakeControlPacket(m);
}

/// The core's control kinds, named for the observer's readers.
const std::array<swarm::core::KindName, 5>& KindNames() {
    static const std::array<swarm::core::KindName, 5> names = [] {
        std::array<swarm::core::KindName, 5> n{};
        for (uint8_t k = 1; k <= 5; ++k) {
            n[k - 1] = {k, core::kindName(k)};
        }
        return n;
    }();
    return names;
}

}  // namespace

TypeId RoutingProtocol::GetTypeId() {
    static TypeId tid =
        TypeId("ns3::beesensor::RoutingProtocol")
            .SetParent<SwarmRoutingBase>()
            .SetGroupName("BeeSensor")
            .AddConstructor<RoutingProtocol>()
            .AddAttribute("Sink",
                          "This node is a sink: it answers forward scouts and takes the events "
                          "and foragers that reach it. Read at initialization.",
                          BooleanValue(false), MakeBooleanAccessor(&RoutingProtocol::m_sink),
                          MakeBooleanChecker())
            .AddAttribute("BroadcastJitter",
                          "Every forward-scout broadcast waits a uniform time in [0, this], so "
                          "relays hidden from each other do not rebroadcast a scout at once and "
                          "collide (docs/fidelity.md, Parameters: forward-scout broadcast jitter).",
                          TimeValue(MilliSeconds(10)),
                          MakeTimeAccessor(&RoutingProtocol::m_broadcastJitter),
                          MakeTimeChecker(Seconds(0)))
            .AddAttribute("PathRemovalByDance",
                          "core::Config::pathRemovalByDance: a path's dance number is its forager "
                          "budget, and a spent path is removed after FORAGERWAIT with no swarm "
                          "back ([SUF12] §4.5.2; docs/fidelity.md, path maintenance). Default "
                          "off, v0's unreturned-forager rule. Read when the router is created.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_pathRemovalByDance),
                          MakeBooleanChecker())
            .AddAttribute("ScoutSuppression",
                          "core::Config::scoutSuppression: a node that hears a neighbour's forward "
                          "scout holds its events instead of scouting, and sends them as transit "
                          "foragers to the neighbour whose beacon has the most energy ([SUF12] "
                          "§4.2.3, §4.3; docs/fidelity.md). Default off. Read when the router is "
                          "created.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&RoutingProtocol::m_scoutSuppression),
                          MakeBooleanChecker());
    SwarmRoutingBase::SetKindNames(tid, KindNames());
    return tid;
}

RoutingProtocol::RoutingProtocol() = default;

RoutingProtocol::~RoutingProtocol() = default;

double RoutingProtocol::EnergyPort::residualEnergyFraction() const {
    if (m_owner.m_energyReader) return m_owner.m_energyReader();
    return m_owner.Energy().residualEnergyFraction();
}

void RoutingProtocol::SetIpv4(Ptr<Ipv4> ipv4) {
    m_l3 = DynamicCast<Ipv4L3Protocol>(ipv4);
    SwarmRoutingBase::SetIpv4(ipv4);
}

void RoutingProtocol::DoInitialize() {
    // The interfaces are up by now (addresses are assigned before the
    // simulation starts), so the node's address is known.
    CreateRouter();
    SwarmRoutingBase::DoInitialize();
}

void RoutingProtocol::DoNodeShutdown() {
    // BeeSensor sends nothing on leaving: neighbours notice through their
    // paths' forager returns (fidelity.md, path maintenance).
    DropRouter();
}

void RoutingProtocol::DoNodeCrash() {
    DropRouter();
}

void RoutingProtocol::DoNodeStart() {
    // a restarted node starts with no paths, tables or pending timers
    CreateRouter();
}

void RoutingProtocol::DropRouter() {
    // The base cancels every pending timer of its own and flushes the deferred
    // queue right after this hook (GoDown); the router's go here.
    m_deferred.clear();
    if (!m_router) return;
    // out of the members first: a sink of the removals may restart the node
    std::shared_ptr<SwarmTimerScheduler> timers = std::move(m_routerTimers);
    std::shared_ptr<core::Router> router = std::move(m_router);
    router->forgetPaths();  // the observer sees them removed
    router->setObserver(nullptr);
    timers->CancelAll();
    // A trace sink may take the node down from inside a call of this very
    // router (#201): it lives on until the event under way is over.
    Simulator::ScheduleNow([timers, router] {});
}

void RoutingProtocol::CreateRouter() {
    // The protocol constants are core::Config's defaults, each sourced in
    // docs/fidelity.md; the default-off switches come from the attributes.
    core::Config config;
    config.pathRemovalByDance = m_pathRemovalByDance;
    config.scoutSuppression = m_scoutSuppression;
    m_routerTimers = std::make_unique<SwarmTimerScheduler>();
    m_router = std::make_unique<core::Router>(ToNodeAddress(MainAddress()), m_sink, config, m_clock,
                                              Rng(), *m_routerTimers, &m_energy);
    m_router->setObserver(&Observer());
    m_router->setControlSink([this, router = m_router.get()](const core::Decision& d) {
        if (!Current(router)) return;
        if (d.action == RouteAction::Broadcast && d.message) {
            // A retry scout: no event. It searches for the events still held;
            // when the queue dropped them all on its own, there is nothing to
            // search for, and the core learns so (its retries stop).
            GetDeferredQueue()->Purge();
            if (!Current(router)) return;  // a drop took the node down
            if (GetDeferredQueue()->Size() == 0) {
                m_router->setQueuedEvents(0);
                return;
            }
            Broadcast(MakeControlPacket(*d.message));
        } else {
            Execute(d, Encode);
        }
    });
    m_router->setRouteReady([this] { Resume(); });
}

void RoutingProtocol::DoDispose() {
    SwarmRoutingBase::DoDispose();
    m_router.reset();
    m_routerTimers.reset();
    m_l3 = nullptr;
    m_lcb = LocalDeliverCallback();
    m_deferred.clear();
}

uint32_t RoutingProtocol::Paths() const {
    return m_router ? static_cast<uint32_t>(m_router->paths().size()) : 0;
}

bool RoutingProtocol::Searching() const {
    return m_router && m_router->searching();
}

Ipv4Address RoutingProtocol::SelectNextHop(Ipv4Address /*dst*/, Ipv4Address /*src*/,
                                           Ipv4Address /*prev*/, Ptr<const Packet> /*p*/) {
    // No next hop in RouteOutput: the core decides per event, with the
    // transport header on. The base sends the packet through the loopback
    // device to RouteInput, which originates it.
    return Ipv4Address();
}

void RoutingProtocol::StartDiscovery(Ipv4Address /*dst*/) {
    // The core already decided: onEvent queued the event and keeps its
    // forward scout going (retried on its timer); RouteReady releases it.
}

bool RoutingProtocol::SubnetBroadcast(Ipv4Address dst) const {
    for (uint32_t i = 0; i < m_l3->GetNInterfaces(); ++i) {
        for (uint32_t j = 0; j < m_l3->GetNAddresses(i); ++j) {
            if (m_l3->GetAddress(i, j).GetBroadcast() == dst) return true;
        }
    }
    return false;
}

uint32_t RoutingProtocol::MinMtu() const {
    uint32_t mtu = 0;
    for (uint32_t i = 0; i < m_l3->GetNInterfaces(); ++i) {
        if (DynamicCast<LoopbackNetDevice>(m_l3->GetNetDevice(i))) continue;
        const uint32_t m = m_l3->GetMtu(i);
        if (mtu == 0 || m < mtu) mtu = m;
    }
    return mtu;
}

bool RoutingProtocol::FitsOneFrame(uint32_t ipPayload) const {
    return ipPayload + Ipv4Header().GetSerializedSize() <= MinMtu();
}

uint32_t RoutingProtocol::MaxEventSize() const {
    // the larger wrapping: a forward scout's IP and UDP headers, the scout,
    // then the event's own IP header (a forager adds only its data header)
    const uint32_t ipHeader = Ipv4Header().GetSerializedSize();
    const uint32_t wrap = ipHeader + UdpHeader().GetSerializedSize() +
                          EncodedSize(static_cast<uint8_t>(core::Kind::ForwardScout)) + ipHeader;
    const uint32_t mtu = MinMtu();
    return mtu > wrap ? mtu - wrap : 0;
}

void RoutingProtocol::Broadcast(Ptr<Packet> p) {
    // through the core's timer port: the base cancels what is pending at
    // dispose, and the draw comes from the seeded stream (org rule 5)
    const double jitter = m_broadcastJitter.GetSeconds() * Rng().uniform();
    Timers().schedule(jitter, [this, p] { BroadcastControl(p); });
}

void RoutingProtocol::SendForager(Ptr<const Packet> payload, const Ipv4Header& header,
                                  const core::DataHeader& h, Ipv4Address next,
                                  const UnicastForwardCallback& ucb) {
    Ptr<Packet> q = AddDataHeader(payload, h);
    Ipv4Header out = header;
    out.SetPayloadSize(q->GetSize());
    ForwardData(q, out, next, ucb);
}

void RoutingProtocol::DropData(Ptr<const Packet> payload, const Ipv4Header& header,
                               const ErrorCallback& ecb) {
    if (ecb.IsNull()) return;
    Ipv4Header out = header;
    out.SetPayloadSize(payload->GetSize());
    ecb(payload, out, Socket::ERROR_NOROUTETOHOST);
}

RoutingProtocol::Outcome RoutingProtocol::Originate(Ptr<const Packet> p, const Ipv4Header& header,
                                                    const UnicastForwardCallback& ucb,
                                                    const ErrorCallback& ecb, bool transit) {
    if (header.GetProtocol() != kUdpProtocol) {
        // BeeSensor carries the sensors' events (UDP); nothing else rides it.
        DropData(p, header, ecb);
        return Outcome::Dropped;
    }
    if (p->GetSize() > MaxEventSize()) {
        // A fragmented forager would lose its header on every fragment but
        // the first, and relays route fragments one by one: an event must fit
        // one frame, in a forager or a forward scout (v0 limit).
        NS_LOG_DEBUG("an event of " << p->GetSize() << " bytes does not fit one frame: dropped");
        DropData(p, header, ecb);
        return Outcome::Dropped;
    }
    const core::Router* router = m_router.get();
    const core::Decision d = (transit ? m_router->onTransitEvent() : m_router->onEvent()).decision;
    if (!Current(router)) {
        DropData(p, header, ecb);
        return Outcome::Dropped;
    }
    NS_LOG_DEBUG("event for " << header.GetDestination() << ": action "
                              << static_cast<int>(d.action) << " next "
                              << ToIpv4Address(d.nextHop));
    switch (d.action) {
    case RouteAction::Unicast:
        SendForager(p, header, std::get<core::DataHeader>(*d.message), ToIpv4Address(d.nextHop),
                    ucb);
        return Outcome::Sent;
    case RouteAction::Broadcast: {
        // the event rides in the forward scout: its IP header, then its payload
        Ptr<Packet> event = p->Copy();
        Ipv4Header h = header;
        h.SetPayloadSize(p->GetSize());
        event->AddHeader(h);
        Broadcast(MakeControlPacket(*d.message, event));
        return Outcome::Sent;
    }
    case RouteAction::Queue:
        m_deferred.insert(header.GetDestination());
        return Outcome::Queued;
    default:
        DropData(p, header, ecb);  // the event cache is full
        return Outcome::Dropped;
    }
}

void RoutingProtocol::Resume() {
    // Every held event, oldest first per destination, offered to onEvent
    // again: sent, held again (keeping its first enqueue time) or dropped.
    const core::Router* router = m_router.get();
    std::set<Ipv4Address> dsts;
    dsts.swap(m_deferred);
    for (const Ipv4Address dst : dsts) {
        std::vector<DeferredPacket> again;
        for (DeferredPacket& e : GetDeferredQueue()->Release(dst)) {
            if (!Current(router)) {  // the node went down: its held events go too
                DropData(e.packet, e.header, e.ecb);
                continue;
            }
            // a held transit event keeps to one transit hop (its hold class)
            switch (Originate(e.packet, e.header, e.ucb, e.ecb, e.holdClass == kTransitHoldClass)) {
            case Outcome::Sent:
                GetDeferredQueue()->NoteForwarded(e);
                break;
            case Outcome::Queued:
                again.push_back(std::move(e));
                break;
            case Outcome::Dropped:
                break;
            }
        }
        if (!Current(router)) {
            for (const DeferredPacket& e : again)
                DropData(e.packet, e.header, e.ecb);
            return;
        }
        if (!again.empty()) {
            m_deferred.insert(dst);
            GetDeferredQueue()->Requeue(std::move(again));
        }
    }
}

bool RoutingProtocol::RouteInput(Ptr<const Packet> p, const Ipv4Header& header,
                                 Ptr<const NetDevice> idev, const UnicastForwardCallback& ucb,
                                 const MulticastForwardCallback& mcb,
                                 const LocalDeliverCallback& lcb, const ErrorCallback& ecb) {
    // The stack's local delivery, kept for the events forward scouts carry:
    // they arrive on the control socket, where no callback comes with them.
    // Every packet a node receives passes here first, the scout included.
    if (!lcb.IsNull()) m_lcb = lcb;
    const Ipv4Address dst = header.GetDestination();
    bool control = false;
    if (header.GetProtocol() == kUdpProtocol) {
        // A control datagram leaves a socket bound to kBeeSensorPort, so both
        // its ports are; a forager starts with the core's header instead.
        UdpHeader udp;
        control = p->GetSize() >= udp.GetSerializedSize() && p->PeekHeader(udp) != 0 &&
                  udp.GetSourcePort() == kBeeSensorPort &&
                  udp.GetDestinationPort() == kBeeSensorPort;
    }
    // Control, broadcast (limited or subnet-directed) and multicast are the
    // base's: only unicast data is an event or a forager.
    // A node that is down routes nothing: the base refuses it.
    if (IsDown() || !m_router || !m_l3 || !idev || control || dst.IsBroadcast() ||
        dst.IsMulticast() || SubnetBroadcast(dst)) {
        return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
    }
    const int32_t iif = m_l3->GetInterfaceForDevice(idev);
    const bool local = m_l3->IsDestinationAddress(dst, iif);
    if (DynamicCast<const LoopbackNetDevice>(idev)) {
        if (local) {
            return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
        }
        // This node's own event, sent here by RouteOutput. It leaves through
        // ucb -> IpForward, which decrements the TTL for a hop no radio
        // carried: add it back (as the base does).
        Ipv4Header own = header;
        own.SetTtl(header.GetTtl() + 1);
        // The deferred queue is the event cache: it drops held events on its
        // own (age, overflow), so the core admits by what it still holds.
        const core::Router* router = m_router.get();
        GetDeferredQueue()->Purge();
        if (!Current(router)) {  // the error callback of a purged event took the node down
            DropData(p, header, ecb);
            return true;
        }
        m_router->setQueuedEvents(GetDeferredQueue()->Size());
        if (Originate(p, own, ucb, ecb) == Outcome::Queued) {
            Defer(p, own, ucb, ecb);  // held until RouteReady
        }
        return true;
    }
    const auto h = PeekDataHeader(p);
    if (!h) {
        if (local) return SwarmRoutingBase::RouteInput(p, header, idev, ucb, mcb, lcb, ecb);
        NS_LOG_DEBUG("a data packet for " << dst << " with no BeeSensor header: dropped");
        DropData(p, header, ecb);
        return true;
    }
    SwarmPrevHopTag prev;
    const swarm::core::NodeAddress from =
        p->PeekPacketTag(prev) ? ToNodeAddress(prev.Get()) : swarm::core::kInvalidAddress;
    core::DataHeader forager = *h;
    const bool transit = m_router->isTransit(forager);
    if (transit) {
        ++m_transitReceived;
        // a neighbour's event for this node's packer (fidelity.md, transit
        // foragers): the core admits it by the events the queue still holds,
        // as for this node's own
        const core::Router* router = m_router.get();
        GetDeferredQueue()->Purge();
        if (!Current(router)) {  // the error callback of a purged event took the node down
            DropData(p, header, ecb);
            return true;
        }
        m_router->setQueuedEvents(GetDeferredQueue()->Size());
    }
    const core::Router* router = m_router.get();
    const core::Decision d = m_router->onData(forager, from);
    if (!Current(router)) {
        DropData(p, header, ecb);
        return true;
    }
    NS_LOG_DEBUG("forager of " << ToIpv4Address(forager.source) << " path " << forager.pathId
                               << ": action " << static_cast<int>(d.action) << " next "
                               << ToIpv4Address(d.nextHop));
    Ptr<Packet> payload = RemoveDataHeader(p);
    if (d.action == RouteAction::Deliver) {
        // the sink: the header comes off and the packet goes up
        if (lcb.IsNull()) return false;
        Ipv4Header up = header;
        up.SetPayloadSize(payload->GetSize());
        lcb(payload, up, static_cast<uint32_t>(iif));
    } else if (d.action == RouteAction::Unicast && d.message && FitsOneFrame(p->GetSize())) {
        SendForager(payload, header, std::get<core::DataHeader>(*d.message),
                    ToIpv4Address(d.nextHop), ucb);
    } else if (transit && d.action == RouteAction::Broadcast && d.message &&
               payload->GetSize() <= MaxEventSize()) {
        // the packer found no path for the neighbour's event: it rides in this
        // node's forward scout, its IP header then its payload, as an own event
        Ptr<Packet> event = payload->Copy();
        Ipv4Header ip = header;
        ip.SetPayloadSize(payload->GetSize());
        event->AddHeader(ip);
        Broadcast(MakeControlPacket(*d.message, event));
    } else if (transit && d.action == RouteAction::Queue) {
        // held in the event cache with this node's own events, until
        // RouteReady; its hold class marks it a transit event for Resume
        Ipv4Header ip = header;
        ip.SetPayloadSize(payload->GetSize());
        m_deferred.insert(ip.GetDestination());
        Defer(payload, ip, ucb, ecb, kTransitHoldClass);
    } else {
        // no forwarding entry for its path, or a smaller MTU here than at the
        // source: a fragmented forager would lose its header past this relay
        DropData(payload, header, ecb);
    }
    return true;
}

void RoutingProtocol::DeliverScoutEvent(Ptr<const Packet> event, Ipv4Address receiver) {
    Ptr<Packet> q = event->Copy();
    Ipv4Header h;
    if (q->GetSize() < h.GetSerializedSize() || q->RemoveHeader(h) == 0 ||
        h.GetPayloadSize() != q->GetSize()) {
        NS_LOG_DEBUG("a forward scout's event is malformed: dropped");
        return;
    }
    const int32_t iif = m_l3->GetInterfaceForAddress(receiver);
    if (iif < 0 || m_lcb.IsNull()) return;
    m_lcb(q, h, static_cast<uint32_t>(iif));
}

void RoutingProtocol::RecvControl(Ptr<Packet> p, Ipv4Address from, Ipv4Address receiver) {
    if (!m_router) return;
    const auto c = DecodeControlPacket(p);
    if (!c) {
        NS_LOG_DEBUG("dropped a malformed control packet from " << from);
        return;
    }
    const swarm::core::NodeAddress f = ToNodeAddress(from);
    const core::Router* router = m_router.get();
    if (const auto* s = std::get_if<core::ForwardScout>(&c->message)) {
        for (const core::Decision& d : m_router->onForwardScout(*s, f)) {
            if (!Current(router)) return;
            if (d.action == RouteAction::Deliver) {
                if (c->payload) DeliverScoutEvent(c->payload, receiver);
            } else if (d.action == RouteAction::Broadcast && d.message) {
                // rebroadcast with the event it carries, if any, unless this
                // node's smaller MTU would fragment it
                Ptr<Packet> out = MakeControlPacket(*d.message, c->payload);
                if (FitsOneFrame(out->GetSize() + UdpHeader().GetSerializedSize())) {
                    Broadcast(out);
                }
            } else {
                Execute(d, Encode);
            }
        }
    } else if (const auto* b = std::get_if<core::BackwardScout>(&c->message)) {
        const core::Decision d = m_router->onBackwardScout(*b, f);
        if (Current(router)) Execute(d, Encode);
    } else if (const auto* w = std::get_if<core::Swarm>(&c->message)) {
        const core::Decision d = m_router->onSwarm(*w, f);
        if (Current(router)) Execute(d, Encode);
    } else if (const auto* bc = std::get_if<core::Beacon>(&c->message)) {
        const core::Decision d = m_router->onBeacon(*bc, f);
        if (Current(router)) Execute(d, Encode);
    }
}

}  // namespace beesensor
}  // namespace ns3
