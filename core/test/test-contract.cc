// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// swarm-core's protocol contract suite (testbench/swarm-contract-tests.h):
// BeeSensor's router on swarm-core's testbench, a plain ctest executable (#196).
//
// The scene: a 3 x 3 grid (nodes 0..8 row by row) with the sink at node 8.
// Nodes 0 and 1 each generate an event every 0.5 s. Both start without a path,
// so both scout; a node more than two hops from the source rebroadcasts a scout
// by a draw from its IRng (Pi), so the seed reaches the air. The links 5 - 8
// and 7 - 8 go down for a while in turn, so paths are lost and searched again.
// Every frame is the message's wire bytes, decoded at each hop.
//
// The suite runs twice: with the default Config, and with the two default-off
// switches on (path removal by dance number, scout suppression).
//
// Of ContractProviders the router takes the energy port and the observer.
//
// ZeroTtlAndSelfLoopPacketsAreDropped is left out ("skip" in the output): its
// messages need a hop limit, and BeeSensor's have none. They count hops up and
// carry no limit; a scout is bounded by the scout cache and Pi, a forager and a
// swarm follow forwarding entries. What the check asks about a message back at
// its origin is ownScoutIsDropped below, for the forward scout.
#include "../beesensor-router.h"
#include "../beesensor-wire.h"

#include "testbench/swarm-contract-tests.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace bs = beesensor::core;
namespace tb = swarm::core::testbench;
using swarm::core::NodeAddress;
using swarm::core::RouteAction;
using swarm::core::Time;

namespace {

using Frame = std::vector<std::uint8_t>;

constexpr int kSide = 3;
constexpr NodeAddress kSink = kSide * kSide - 1;
constexpr Time kInterval = 0.5;

/// The testbench gives its clock const; the router takes IClock&.
class NodeClock : public swarm::core::IClock {
public:
    explicit NodeClock(const swarm::core::IClock& clock) : clock_(clock) {}
    Time now() const override { return clock_.now(); }

private:
    const swarm::core::IClock& clock_;
};

/// One BeeSensor node: the router, the events it holds, and the scene's
/// events from this node.
class BeeSensorNode : public tb::INodeAdapter<Frame> {
public:
    BeeSensorNode(tb::NodePorts<Frame>& ports, const tb::ContractProviders& providers,
                  const bs::Config& config, Time until)
        : ports_(ports), clock_(ports.clock()),
          router_(ports.address(), ports.address() == kSink, config, clock_, ports.rng(),
                  ports.timers(), providers.energy),
          until_(until) {
        router_.setObserver(providers.observer);
        router_.setControlSink([this](const bs::Decision& d) { carry(d); });
        router_.setRouteReady([this] { releaseHeld(); });
    }

    void start() override {
        if (ports_.address() == 0 || ports_.address() == 1) {
            ports_.schedule(kInterval, [this] { generate(); });
        }
    }

    void receive(NodeAddress from, const Frame& frame) override {
        // The codec on every hop: a frame that does not decode is dropped.
        std::optional<bs::Message> message = bs::decode(frame);
        if (!message) return;
        std::visit([this, from](auto& m) { handle(m, from); }, *message);
    }

private:
    void handle(const bs::ForwardScout& m, NodeAddress from) {
        for (const bs::Decision& d : router_.onForwardScout(m, from))
            carry(d);
    }
    void handle(const bs::BackwardScout& m, NodeAddress from) {
        carry(router_.onBackwardScout(m, from));
    }
    void handle(const bs::Swarm& m, NodeAddress from) { carry(router_.onSwarm(m, from)); }
    void handle(const bs::Beacon& m, NodeAddress from) { carry(router_.onBeacon(m, from)); }
    void handle(bs::DataHeader& m, NodeAddress from) {
        const bool transit = router_.isTransit(m);
        const bs::Decision d = router_.onData(m, from);
        if (transit && d.action == RouteAction::Queue) ++heldTransit_;
        carry(d);
    }

    void generate() {
        originate(false);
        if (ports_.clock().now() + kInterval < until_) {
            ports_.schedule(kInterval, [this] { generate(); });
        }
    }

    void originate(bool transit) {
        const bs::Decision d =
            transit ? router_.onTransitEvent().decision : router_.onEvent().decision;
        if (d.action == RouteAction::Queue) ++(transit ? heldTransit_ : held_);
        carry(d);
    }

    /// A path exists: each held event goes to the packer again.
    void releaseHeld() {
        const std::size_t own = std::exchange(held_, 0);
        const std::size_t transit = std::exchange(heldTransit_, 0);
        for (std::size_t i = 0; i < own; ++i)
            originate(false);
        for (std::size_t i = 0; i < transit; ++i)
            originate(true);
    }

    /// A Unicast or a Broadcast goes on the air; every other action stays here.
    void carry(const bs::Decision& d) {
        if (!d.message) return;
        if (d.action == RouteAction::Broadcast) ports_.broadcast(bs::encode(*d.message));
        if (d.action == RouteAction::Unicast) ports_.unicast(d.nextHop, bs::encode(*d.message));
    }

    tb::NodePorts<Frame>& ports_;
    NodeClock clock_;
    bs::Router router_;
    Time until_;
    std::size_t held_ = 0;
    std::size_t heldTransit_ = 0;
};

std::uint64_t fnv1a(const Frame& bytes) {
    std::uint64_t h = 0xCBF29CE484222325ULL;
    for (std::uint8_t b : bytes) {
        h ^= b;
        h *= 0x100000001B3ULL;
    }
    return h;
}

std::uint8_t kindOf(const Frame& f) {
    return f.size() > 1 ? f[1] : std::uint8_t{0};  // the kind byte, after the version byte
}

tb::ContractSpec<Frame> scene(const bs::Config& config) {
    tb::ContractSpec<Frame> spec;
    spec.topology = tb::Topology(kSide * kSide);
    for (int r = 0; r < kSide; ++r) {
        for (int c = 0; c < kSide; ++c) {
            const int n = kSide * r + c;
            if (c + 1 < kSide) spec.topology.connect(n, n + 1);
            if (r + 1 < kSide) spec.topology.connect(n, n + kSide);
        }
    }
    const Time until = spec.duration;
    spec.factory = [config, until](tb::NodePorts<Frame>& p, const tb::ContractProviders& prov)
        -> std::unique_ptr<tb::INodeAdapter<Frame>> {
        return std::make_unique<BeeSensorNode>(p, prov, config, until);
    };
    spec.script = [](tb::Network<Frame>& net) {
        net.linkAt(3.0, 5, kSink, false);
        net.linkAt(5.0, 5, kSink, true);
        net.linkAt(5.0, 7, kSink, false);
        net.linkAt(8.0, 7, kSink, true);
    };
    spec.kindOf = kindOf;
    spec.payloadHash = fnv1a;
    return spec;
}

/// The scene run once with no provider; `scout`, if any, is handed to node 1 as
/// from node 0 at half time.
std::unique_ptr<tb::Network<Frame>> run(const tb::ContractSpec<Frame>& spec,
                                        const std::optional<bs::ForwardScout>& scout = {}) {
    tb::NetworkConfig config = spec.config;
    config.seed = spec.seed;
    auto net = std::make_unique<tb::Network<Frame>>(spec.topology, config, spec.kindOf);
    net->install([&](tb::NodePorts<Frame>& p) { return spec.factory(p, {}); });
    spec.script(*net);
    if (scout) {
        net->at(spec.duration / 2,
                [&n = *net, f = bs::encode(*scout)] { n.node(1).receive(0, f); });
    }
    net->run(spec.duration, spec.maxEvents);
    return net;
}

/// A forward scout back at its source changes nothing on the air; the same
/// scout from another source does (the control case).
bool ownScoutIsDropped(const tb::ContractSpec<Frame>& spec) {
    constexpr std::uint32_t kProbeId = 0x40000000U;  // no node of the scene gets this far
    const std::uint64_t base = run(spec)->digest();
    bs::ForwardScout scout;
    scout.scoutId = kProbeId;
    scout.source = 0;
    const bool live = run(spec, scout)->digest() != base;
    scout.source = 1;
    const bool own = run(spec, scout)->digest() == base;
    std::printf("%s OwnForwardScoutIsDropped\n", live && own ? "ok  " : "FAIL");
    if (!live) std::printf("     another node's scout changed nothing: the check proves nothing\n");
    if (!own) std::printf("     a scout back at its source was acted on, not dropped\n");
    return live && own;
}

/// Every kind of message the configuration has is on the air, or the checks
/// would say nothing about it.
bool sceneCoversEveryKind(const tb::ContractSpec<Frame>& spec, bool beacons) {
    const auto net = run(spec);
    std::vector<bs::Kind> kinds{bs::Kind::ForwardScout, bs::Kind::BackwardScout, bs::Kind::Swarm,
                                bs::Kind::Data};
    if (beacons) kinds.push_back(bs::Kind::Beacon);
    bool all = true;
    std::printf("     sent:");
    for (bs::Kind k : kinds) {
        const std::uint64_t n = net->sent(static_cast<std::uint8_t>(k));
        std::printf(" %s %llu", bs::kindName(static_cast<std::uint8_t>(k)),
                    static_cast<unsigned long long>(n));
        all = all && n > 0;
    }
    std::printf("\n%s SceneCoversEveryKind\n", all ? "ok  " : "FAIL");
    return all;
}

int runWith(const char* name, const bs::Config& config, bool beacons) {
    std::printf("-- %s\n", name);
    const tb::ContractSpec<Frame> spec = scene(config);
    int failed = tb::runProtocolContract(spec);
    if (!ownScoutIsDropped(spec)) ++failed;
    if (!sceneCoversEveryKind(spec, beacons)) ++failed;
    return failed;
}

}  // namespace

int main() {
    bs::Config switches;
    switches.pathRemovalByDance = true;
    switches.scoutSuppression = true;
    const int failed = runWith("default Config", bs::Config{}, false) +
                       runWith("pathRemovalByDance and scoutSuppression on", switches, true);
    return failed == 0 ? 0 : 1;
}
