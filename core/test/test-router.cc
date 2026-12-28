// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// The router's rules, each against its docs/fidelity.md row, and end to end on
// small topologies.
#include "beesensor-core-tests.h"
#include "beesensor-router.h"
#include "beesensor-test-support.h"

#include <functional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace beesensor::core::test {

namespace {

// 0 - 1 - 2 - 3 - 4, node 4 the sink
const std::vector<std::pair<int, int>> kLine{{0, 1}, {1, 2}, {2, 3}, {3, 4}};

struct Solo {
    FakeClock clock;
    FakeRng rng;
    FakeTimers timers{clock};
    FakeEnergy energy;
    Router router;
    explicit Solo(bool sink = false, Config config = {})
        : router(10, sink, config, clock, rng, timers, &energy) {}
};

}  // namespace

void TestPackerLaunchesScoutThenQueues(Checker& c) {
    Config config;
    config.eventCacheSize = 2;
    Solo s(false, config);
    auto first = s.router.onEvent().decision;
    c.expect(first.action == RouteAction::Broadcast &&
                 std::holds_alternative<ForwardScout>(*first.message),
             "no path: the event leaves in a broadcast forward scout");
    const auto& scout = std::get<ForwardScout>(*first.message);
    c.expect(scout.source == 10 && scout.hops == 0 && scout.energy == kEnergyUnset,
             "the scout starts with hops 0 and the infinite energy value");
    c.expect(s.router.onEvent().decision.action == RouteAction::Queue, "the next event waits");
    c.expect(s.router.onEvent().decision.action == RouteAction::Queue, "and the next");
    c.expect(s.router.onEvent().decision.action == RouteAction::Drop,
             "beyond the event cache the event is dropped (golden rule 7)");
    s.router.setQueuedEvents(1);  // the host's queue lost one of the two held events
    c.expect(s.router.onEvent().decision.action == RouteAction::Queue,
             "the cache counts the events the host still holds, not the lost");
    c.expect(s.router.onEvent().decision.action == RouteAction::Drop, "then it is full again");
    s.clock.t = config.scoutTimeout + 0.01;
    c.expect(s.router.onEvent().decision.action == RouteAction::Broadcast,
             "after the scout timeout a new forward scout leaves");
}

void TestForwardScoutRebroadcastRule(Checker& c) {
    Solo s;
    s.energy.level = 0.4;
    s.rng.fixed = 0.9;  // above Pi: only the HL rule can rebroadcast
    auto near = s.router.onForwardScout(ForwardScout{1, 0, 1, kEnergyUnset}, 0);
    c.expect(near.size() == 1 && near[0].action == RouteAction::Broadcast,
             "within HL hops the scout is rebroadcast unconditionally");
    const auto& fwd = std::get<ForwardScout>(*near[0].message);
    c.expect(fwd.hops == 2, "the hop count is incremented");
    c.expect(fwd.energy == 4000, "the energy field takes the node's lower level");

    auto dup = s.router.onForwardScout(ForwardScout{1, 0, 1, kEnergyUnset}, 3);
    c.expect(dup.size() == 1 && dup[0].action == RouteAction::Drop, "a duplicate is dropped");

    auto far = s.router.onForwardScout(ForwardScout{2, 0, 5, kEnergyUnset}, 0);
    c.expect(far.size() == 1 && far[0].action == RouteAction::Drop,
             "beyond HL a draw above Pi suppresses the rebroadcast");
    s.rng.fixed = 0.1;
    auto far2 = s.router.onForwardScout(ForwardScout{3, 0, 5, kEnergyUnset}, 0);
    c.expect(far2.size() == 1 && far2[0].action == RouteAction::Broadcast,
             "beyond HL a draw below Pi rebroadcasts");
}

void TestScoutReplicaKeepsTheBetterPreviousHop(Checker& c) {
    // [SUF12] §4.2.1: a later copy is killed; if the first was rebroadcast, a
    // copy with a higher reward R = E/H (eq. (1)) takes over its previous hop
    Solo s;
    s.energy.level = 0.4;
    s.rng.fixed = 0.1;  // below Pi: the first copy is rebroadcast
    auto first = s.router.onForwardScout(ForwardScout{1, 0, 3, 2000}, 5);  // R = 0.2 / 4
    c.expect(first.size() == 1 && first[0].action == RouteAction::Broadcast, "first copy goes on");
    auto better = s.router.onForwardScout(ForwardScout{1, 0, 1, 9000}, 6);  // R = 0.4 / 2
    c.expect(better.size() == 1 && better[0].action == RouteAction::Drop, "the replica is killed");
    s.router.onForwardScout(ForwardScout{1, 0, 0, 1000}, 7);  // R = 0.1 / 1: not better
    auto back = s.router.onBackwardScout(BackwardScout{1, 0, 9, 11, 5, kEnergyUnset}, 8);
    c.expect(back.action == RouteAction::Unicast && back.nextHop == 6,
             "the backward scout follows the higher-reward replica's previous hop (" +
                 std::to_string(back.nextHop) + ")");
    if (back.message) {
        // the sink counted 5 hops along the first copy (4 of them back to the
        // source from here); the replica's side is 2: the path is 5 - 4 + 2
        c.expect(std::get<BackwardScout>(*back.message).hops == 3,
                 "the backward scout carries the chosen route's hop count (" +
                     std::to_string(std::get<BackwardScout>(*back.message).hops) + ")");
    }

    // a first copy that was dropped kills every replica, better or not
    s.rng.fixed = 0.9;  // above Pi, beyond HL: dropped
    s.router.onForwardScout(ForwardScout{2, 0, 5, 1000}, 5);
    s.router.onForwardScout(ForwardScout{2, 0, 0, 9000}, 6);
    s.rng.fixed = 0.1;
    auto stale = s.router.onBackwardScout(BackwardScout{2, 0, 9, 12, 5, kEnergyUnset}, 8);
    c.expect(stale.nextHop == 5, "a dropped first copy keeps its own previous hop (" +
                                     std::to_string(stale.nextHop) + ")");
}

void TestSinkAnswersEachNeighbour(Checker& c) {
    Config config;
    config.maxPaths = 2;
    Solo s(true, config);
    auto a = s.router.onForwardScout(ForwardScout{1, 0, 2, 3000}, 5);
    c.expect(a.size() == 2 && a[0].action == RouteAction::Deliver,
             "the first copy delivers the event in its payload");
    c.expect(a[1].action == RouteAction::Unicast && a[1].nextHop == 5,
             "and a backward scout goes back to the neighbour it came from");
    const auto& b = std::get<BackwardScout>(*a[1].message);
    c.expect(b.sink == 10 && b.source == 0 && b.hops == 3 && b.energy == kEnergyUnset,
             "the backward scout names the sink, the path length, and resets the energy");
    auto again = s.router.onForwardScout(ForwardScout{1, 0, 2, 3000}, 5);
    c.expect(again.empty(), "a second copy from the same neighbour adds nothing");
    auto other = s.router.onForwardScout(ForwardScout{1, 0, 3, 3000}, 6);
    c.expect(other.size() == 1 && other[0].action == RouteAction::Unicast && other[0].nextHop == 6,
             "a copy from another neighbour opens another path, without a second delivery");
    c.expect(std::get<BackwardScout>(*other[0].message).pathId != b.pathId, "with its own path ID");
    auto third = s.router.onForwardScout(ForwardScout{1, 0, 3, 3000}, 7);
    c.expect(third.empty(), "at most maxPaths paths per generation");
}

void TestBackwardScoutDisjointAndLoopFree(Checker& c) {
    Solo s;
    s.router.onForwardScout(ForwardScout{1, 0, 0, kEnergyUnset}, 0);  // from the source, node 0
    auto first = s.router.onBackwardScout(BackwardScout{1, 0, 9, 11, 3, kEnergyUnset}, 8);
    c.expect(first.action == RouteAction::Unicast && first.nextHop == 0,
             "the backward scout goes to the previous hop the forward scout came from");
    c.expect(s.router.forwardingEntries() == 1, "and leaves a forwarding entry");
    auto second = s.router.onBackwardScout(BackwardScout{1, 0, 9, 12, 3, kEnergyUnset}, 7);
    c.expect(second.action == RouteAction::Drop,
             "a second path of the same generation is refused: paths are node-disjoint");
    auto loop = s.router.onBackwardScout(BackwardScout{1, 0, 9, 11, 3, kEnergyUnset}, 8);
    c.expect(loop.action == RouteAction::Drop && s.router.forwardingEntries() == 0,
             "a backward scout visiting twice is dropped and its entry flushed");
    auto stray = s.router.onBackwardScout(BackwardScout{99, 0, 9, 13, 3, kEnergyUnset}, 8);
    c.expect(stray.action == RouteAction::Drop, "no forward scout passed: dropped");
}

void TestLineEndToEnd(Checker& c) {
    Net net(5, kLine, {4});
    auto d = net.event(0);
    c.expect(d.action == RouteAction::Broadcast, "the source scouts");
    net.run();
    c.expect(net.delivered[4] == 1, "the scout's event reaches the sink");
    const auto& paths = net.at(0).paths();
    c.expect(paths.size() == 1, "the backward scout builds one path on a line");
    if (paths.empty()) return;
    c.expect(paths[0].nextHop == 1 && paths[0].hops == 4 && paths[0].sink == 4,
             "via neighbour 1, four hops, to sink 4");
    c.expect(!net.at(0).searching(), "the search is over");

    for (int i = 0; i < 3; ++i)
        c.expect(net.event(0).action == RouteAction::Unicast, "foragers go");
    net.run();
    c.expect(net.delivered[4] == 4, "three foragers delivered");
    c.expect(net.at(0).paths()[0].outstanding == 3, "three foragers out");
    net.advance(0.6);  // past sinkSwarmWait
    c.expect(net.transmissions[Kind::Swarm] == 4, "one swarm, four hops back");
    c.expect(net.at(0).paths().size() == 1 && net.at(0).paths()[0].outstanding == 0,
             "the swarm returns all three foragers and the path lives");
}

void TestEventsQueuedDuringDiscoveryReleased(Checker& c) {
    Net net(5, kLine, {4});
    net.event(0);
    c.expect(net.event(0).action == RouteAction::Queue, "a second event waits for the path");
    net.run();
    c.expect(net.routeReady[0] == 1, "the path's arrival releases the waiting events");
    c.expect(net.at(0).queuedEvents() == 0, "and empties the cache");
}

void TestPathLostWithoutSwarm(Checker& c) {
    Net net(5, kLine, {4});
    net.event(0);
    net.run();
    net.event(0);
    // the forager is lost: the queue is not run, so nothing returns
    net.timers.advance(1.2);  // past FORG (1 s)
    c.expect(net.at(0).paths().empty(), "unreturned foragers past FORG remove the path");
}

void TestIdlePathExpires(Checker& c) {
    Net net(5, kLine, {4});
    net.event(0);
    net.run();
    c.expect(net.at(0).paths().size() == 1, "a path");
    net.advance(10.5);
    c.expect(net.at(0).paths().empty(), "no forager for the forager TTL: the path expires");
}

void TestForgottenPathsAreReported(Checker& c) {
    struct Routes : swarm::core::IRouterObserver {
        std::vector<std::pair<NodeAddress, NodeAddress>> held;  // (sink, next hop)
        int removals = 0;
        void onRouteChanged(NodeAddress dest, NodeAddress nextHop, bool added) override {
            const std::pair route{dest, nextHop};
            if (added) {
                held.push_back(route);
            } else {
                ++removals;
                std::erase(held, route);
            }
        }
    } routes;
    Solo s;
    s.router.setObserver(&routes);
    s.router.onEvent();
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 9000}, 1);
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 2, 9000}, 2);
    c.expect(s.router.paths().size() == 2 && routes.held.size() == 2, "two paths, both reported");
    s.router.forgetPaths();
    c.expect(s.router.paths().empty(), "no path is left");
    c.expect(routes.removals == 2 && routes.held.empty(), "each is reported removed, once");
    s.router.forgetPaths();
    c.expect(routes.removals == 2, "nothing is reported twice");
}

void TestDisjointPathsOnDiamond(Checker& c) {
    // 0 - {1, 2} - 3, sink 3: two node-disjoint paths
    Net net(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}}, {3});
    net.event(0);
    net.run();
    const auto& paths = net.at(0).paths();
    c.expect(paths.size() == 2, "two disjoint paths on a diamond");
    if (paths.size() == 2) {
        c.expect(paths[0].nextHop != paths[1].nextHop, "through different neighbours");
    }
}

void TestStochasticChoiceByReward(Checker& c) {
    // a long forager TTL: the poorer path must not expire idle between its
    // rare foragers, so the split alone is measured
    Config config;
    config.foragerTtl = 1000;
    Net net(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}}, {3}, config);
    net.energies[1]->level = 0.9;
    net.energies[2]->level = 0.3;
    net.event(0);
    net.run();
    auto& paths = net.at(0).paths();
    c.expect(paths.size() == 2, "two paths");
    if (paths.size() != 2) return;
    const Path& rich = paths[0].nextHop == 1 ? paths[0] : paths[1];
    const Path& poor = paths[0].nextHop == 1 ? paths[1] : paths[0];
    c.expect(rich.energy == 9000 && poor.energy == 3000, "each path carries its least energy");
    c.expect(reward(rich) > reward(poor), "the richer path has the higher reward");
    int viaRich = 0;
    for (int i = 0; i < 400; ++i) {
        auto d = net.event(0);
        if (d.nextHop == 1) ++viaRich;
        net.run();
        net.advance(net.clock.t + 0.6);
    }
    // equal hops: DN 9 against 3, rho(rich) = 9 / (9 + 3) = 0.75 ([SUF12] eq. (3)).
    // Each forager's swarm returns before the next event and starts a new
    // window ([SUF12] §4.3), so every forager is the first of a window of
    // M = 10 split 8 : 2 (7.5 : 2.5, the tied remainder to the older path)
    c.expect(viaRich > 260 && viaRich < 340, "events split by dance number (" +
                                                 std::to_string(viaRich) +
                                                 " of 400 on the richer path)");
}

void TestChoiceByDanceNumber(Checker& c) {
    // [SUF12] §4.2.2: DN_n by eq. (2) when the backward scout reaches the
    // source, the next hop drawn by eq. (3); hops play no part at the source
    c.expect(danceNumber(kEnergyUnset, 0, Config{}) == 10 && danceNumber(9000, 0, Config{}) == 9 &&
                 danceNumber(0, 5, Config{}) == 0,
             "eq. (2) with beta = 1, gamma = 0.1, alpha(e) = 1 + e: 10 * E * (1 + e), rounded up");
    Config odd;
    odd.danceGamma = 0;
    c.expect(danceNumber(kEnergyUnset, 0, odd) == 0, "gamma 0: no dance, not a division by zero");
    odd.danceGamma = 1e-9;
    c.expect(danceNumber(kEnergyUnset, 0, odd) == 0xFFFF, "the dance number is capped (rule 7)");
    Solo s;
    s.router.onEvent();  // the scout carries the first event
    s.router.onEvent();  // two more wait: alpha(e) = 3
    s.router.onEvent();
    // B first, while two events wait: long and rich; then A: short and poor
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 6, 9000}, 2);
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 3000}, 1);
    const auto& paths = s.router.paths();
    c.expect(paths.size() == 2, "two paths");
    if (paths.size() != 2) return;
    const Path& b = paths[0].pathId == 202 ? paths[0] : paths[1];
    const Path& a = paths[0].pathId == 202 ? paths[1] : paths[0];
    c.expect(b.dance == 27, "B dances ceil(0.9 / 0.1 * 3) = 27 (" + std::to_string(b.dance) + ")");
    c.expect(a.dance == 3,
             "A, with nothing waiting, ceil(0.3 / 0.1) = 3 (" + std::to_string(a.dance) + ")");
    c.expect(reward(a) > reward(b), "eq. (1) would prefer the short path A");
    // rho(B) = 27 / 30: a draw of 0.4 lands on B; by reward (rho(A) = 2/3) it lands on A
    s.rng.fixed = 0.4;
    c.expect(s.router.onEvent().decision.nextHop == 2, "eq. (3) sends the forager by DN, to B");
    s.router.onSwarm(Swarm{10, 9, 101, 0, 1, 9000}, 1);
    const auto& after = s.router.paths();
    const Path& a2 = after[0].pathId == 101 ? after[0] : after[1];
    c.expect(a2.dance == 9, "a returning swarm recomputes A's dance number from its energy (" +
                                std::to_string(a2.dance) + ")");
}

void TestPathRetentionByDanceNumber(Checker& c) {
    // the path cap's eviction and the E_th floor's "better path" compare
    // dance numbers, not eq. (1)'s reward
    Config one;
    one.maxPaths = 1;
    Solo s(false, one);
    s.router.onEvent();
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 3000}, 1);  // DN 3, R 0.3
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 6, 9000}, 2);  // DN 9, R 0.15
    const auto& kept = s.router.paths();
    c.expect(kept.size() == 1 && kept[0].pathId == 202,
             "at the cap, the higher dance number replaces the higher reward");

    Solo f;
    f.router.onEvent();
    f.router.onBackwardScout(BackwardScout{1, 10, 9, 301, 30, 9000}, 1);  // DN 9, R 0.03
    f.router.onBackwardScout(BackwardScout{1, 10, 9, 302, 1, 9000}, 2);
    f.router.onSwarm(Swarm{10, 9, 302, 0, 1, 500}, 2);  // below pL: DN 1, R 0.05
    const auto& left = f.router.paths();
    c.expect(left.size() == 1 && left[0].pathId == 301,
             "below pL, a path goes when another has a higher dance number, whatever its reward");
}

void TestForagerWindowSplit(Checker& c) {
    // [SUF12] §4.3: a window of M events is split M * rho per path, not one
    // independent draw per event; a returning swarm refreshes the split
    Config config;
    config.foragerWindow = 4;
    Solo s(false, config);
    s.router.onEvent();
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 2, 9000}, 1);  // DN 9
    s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 2, 3000}, 2);  // DN 3
    s.rng.fixed = 0.0;  // a draw that would always land on the first path
    int viaRich = 0;
    for (int i = 0; i < 4; ++i)
        viaRich += s.router.onEvent().decision.nextHop == 1 ? 1 : 0;
    c.expect(viaRich == 3, "one window of M = 4 sends 4 * 9/12 = 3 via the richer path (" +
                               std::to_string(viaRich) + ")");
    for (int i = 0; i < 4; ++i)
        viaRich += s.router.onEvent().decision.nextHop == 1 ? 1 : 0;
    c.expect(viaRich == 6, "and the next window again 3 of 4 (" + std::to_string(viaRich) + ")");
    s.router.onEvent();  // the first forager of a new window: via the richer path
    s.router.onSwarm(Swarm{10, 9, 202, 0, 2, 9000}, 2);  // the poorer path is now as rich
    int viaOther = 0;
    for (int i = 0; i < 4; ++i)
        viaOther += s.router.onEvent().decision.nextHop == 2 ? 1 : 0;
    c.expect(viaOther == 2, "the swarm's return starts a new window, split 2 and 2 (" +
                                std::to_string(viaOther) + " via the other path)");

    // a split that is not whole: M = 3 over equal dance numbers gives 1.5 each;
    // the tied remainder goes to the older path, in every window
    Config three;
    three.foragerWindow = 3;
    Solo e(false, three);
    e.router.onEvent();
    e.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 2, 9000}, 1);  // older
    e.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 2, 9000}, 2);  // newer, same DN
    e.rng.fixed = 0.0;
    int viaOlder = 0;
    for (int i = 0; i < 6; ++i)
        viaOlder += e.router.onEvent().decision.nextHop == 1 ? 1 : 0;
    c.expect(viaOlder == 4, "two windows of M = 3 send 2 + 2 via the older path, 1 + 1 via the "
                            "newer (" +
                                std::to_string(viaOlder) + " via the older)");
}

void TestEnergyFloorDropsPath(Checker& c) {
    Net net(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}}, {3});
    net.energies[1]->level = 0.9;
    net.energies[2]->level = 0.5;
    net.event(0);
    net.run();
    c.expect(net.at(0).paths().size() == 2, "two paths");
    net.energies[2]->level = 0.05;  // below pL = 0.1
    for (int i = 0; i < 20; ++i)
        net.event(0);
    net.run();
    net.advance(0.6);
    const auto& paths = net.at(0).paths();
    c.expect(paths.size() == 1 && paths[0].nextHop == 1,
             "a path below pL is dropped when a better one exists");
}

void TestTablesAreBounded(Checker& c) {
    Config config;
    config.scoutCacheSize = 4;
    Solo s(false, config);
    for (std::uint32_t i = 0; i < 20; ++i)
        s.router.onForwardScout(ForwardScout{i, 0, 0, 0}, 0);
    c.expect(s.router.scoutCacheEntries() <= 4, "the scout cache keeps its cap (golden rule 7)");
}

void TestDeterminism(Checker& c) {
    auto runOnce = [] {
        // a 3 x 3 grid, sink in the corner, sources elsewhere
        std::vector<std::pair<int, int>> grid;
        for (int r = 0; r < 3; ++r) {
            for (int col = 0; col < 3; ++col) {
                const int n = r * 3 + col;
                if (col < 2) grid.emplace_back(n, n + 1);
                if (r < 2) grid.emplace_back(n, n + 3);
            }
        }
        Net net(9, grid, {8}, {}, 42);
        for (int i = 0; i < 9; ++i)
            net.energies[static_cast<std::size_t>(i)]->level = 1.0 - 0.05 * i;
        for (int t = 0; t < 50; ++t) {
            net.event(t % 4);
            net.run();
            net.advance(net.clock.t + 0.3);
        }
        std::vector<int> out{net.delivered[8]};
        for (auto [k, v] : net.transmissions)
            out.push_back(v);
        return out;
    };
    const auto a = runOnce();
    const auto b = runOnce();
    c.expect(a == b, "a fixed seed gives the same run (golden rule 5)");
    c.expect(!a.empty() && a[0] >= 45, "and the grid delivers nearly every event");
}

namespace {

// Gives `s` (a relay, node 10) the forwarding entry of path `pathId` towards
// sink 9, from a generation `gen` that source 0 scouted.
void relayPath(Solo& s, std::uint32_t gen, std::uint32_t pathId) {
    s.router.onForwardScout(ForwardScout{gen, 0, 0, kEnergyUnset}, 0);
    s.router.onBackwardScout(BackwardScout{gen, 0, 9, pathId, 3, kEnergyUnset}, 8);
}

}  // namespace

namespace {

// Counts removals and calls `back` once, from the first report of a kind
// that is asked for.
struct CallsBack : swarm::core::IRouterObserver {
    enum class On { Removal, Sent, Data } on = On::Removal;
    std::function<void()> back;
    std::vector<NodeAddress> removed;  // next hops
    int added = 0;
    void fire(On what) {
        if (what != on) return;
        if (auto call = std::exchange(back, nullptr)) call();
    }
    void onRouteChanged(NodeAddress, NodeAddress nextHop, bool isAdded) override {
        if (isAdded) {
            ++added;
            return;
        }
        removed.push_back(nextHop);
        fire(On::Removal);
    }
    void onControlSent(std::uint8_t, bool, std::uint32_t) override { fire(On::Sent); }
    void onDataDecision(NodeAddress, RouteAction) override { fire(On::Data); }
};

using Hops = std::vector<NodeAddress>;

}  // namespace

// An observer must not use the router it hears, but is tolerated: the tables
// are changed before it is told, and nothing the router still holds can move.
void TestObserverMayCallBackOnPaths(Checker& c) {
    const auto addThree = [](Solo& s) {
        for (std::uint32_t i = 0; i < 3; ++i)
            s.router.onBackwardScout(BackwardScout{1, 10, 9, 500 + i, 1, 9000},
                                     static_cast<NodeAddress>(50 + i));
    };
    {
        Solo s;
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onEvent();
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 9000}, 1);
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 2, 9000}, 2);
        s.clock.t = 10.5;  // both idle past the forager TTL
        seen.back = [&] { addThree(s); };
        s.router.paths();
        c.expect(seen.removed == Hops{1, 2}, "expiry: each path is reported removed once");
        c.expect(s.router.paths().size() == 3 && seen.added == 5,
                 "expiry: the paths added from the report are kept");
    }
    {
        Config config;
        config.pathRemovalByDance = true;
        config.foragerTtl = 1000;
        Solo s(false, config);
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onEvent();
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 1000}, 1);  // DN 1
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 2, 1000}, 2);
        s.router.onEvent();
        s.router.onEvent();  // both budgets spent
        seen.back = [&] { addThree(s); };
        s.timers.advance(config.foragerReturnWait);
        c.expect(seen.removed == Hops{1, 2}, "dance timer: each path is reported removed once");
        c.expect(s.router.paths().size() == 3,
                 "dance timer: the paths added from the report are kept");
    }
    {
        Config one;
        one.maxPaths = 1;
        Solo s(false, one);
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onEvent();
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 3000}, 1);
        seen.back = [&] {
            c.expect(s.router.paths().empty(), "cap: the evicted path is gone when reported");
            s.router.onBackwardScout(BackwardScout{1, 10, 9, 303, 1, 5000}, 3);
        };
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 1, 9000}, 2);
        c.expect(s.router.paths().size() == 1 && s.router.paths()[0].nextHop == 2,
                 "cap: it holds, and the best path stays");
        c.expect(seen.removed == Hops{1, 3} && seen.added == 3, "cap: each eviction is reported");
    }
    {
        // a call back that puts a weak path back at every removal
        Config one;
        one.maxPaths = 1;
        Solo s(false, one);
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onEvent();
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 3000}, 1);
        std::uint32_t id = 300;
        std::function<void()> refill = [&] {
            if (id == 320) return;  // bounds the loop under test
            seen.back = refill;
            s.router.onBackwardScout(BackwardScout{1, 10, 9, id++, 1, 1000}, 3);
        };
        seen.back = refill;
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 1, 9000}, 2);
        c.expect(id == 301 && s.router.paths().size() == 1,
                 "cap: refilled at each removal, it ends");
        c.expect(static_cast<std::size_t>(seen.added) ==
                     seen.removed.size() + s.router.paths().size(),
                 "cap: refilled, every path is reported in and out once");
    }
    {
        // the first removal of a batch forgets the paths and takes the observer away
        Solo s;
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onEvent();
        for (std::uint32_t i = 1; i <= 3; ++i)
            s.router.onBackwardScout(BackwardScout{1, 10, 9, 100 * i, 1, 9000},
                                     static_cast<NodeAddress>(i));
        s.clock.t = 10.5;  // all idle past the forager TTL
        seen.back = [&] {
            s.router.forgetPaths();
            s.router.setObserver(nullptr);
        };
        s.router.paths();
        c.expect(seen.removed == Hops{1, 2, 3}, "a node down from a batch reports all of it");
    }
    {
        Solo s;
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onEvent();
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 101, 1, 9000}, 1);
        s.router.onBackwardScout(BackwardScout{1, 10, 9, 202, 1, 9000}, 2);
        seen.back = [&] { s.router.forgetPaths(); };
        s.router.onSwarm(Swarm{10, 9, 202, 0, 1, 500}, 2);  // below pL
        c.expect(seen.removed == Hops{2, 1} && s.router.paths().empty(),
                 "pL: all paths forgotten from the report, each reported once");
    }
}

void TestObserverMayCallBackOnForwarding(Checker& c) {
    // a second visit of the backward scout flushes the entry in use (a loop)
    const auto flush = [](Solo& s, NodeAddress sink) {
        s.router.onBackwardScout(BackwardScout{1, 0, sink, 11, 3, kEnergyUnset}, 8);
    };
    {
        Solo s;
        CallsBack seen;
        s.router.setObserver(&seen);
        relayPath(s, 1, 11);
        seen.on = CallsBack::On::Data;
        seen.back = [&] { flush(s, 9); };
        DataHeader h{0, 9, 11, 1, kEnergyUnset};
        const Decision d = s.router.onData(h, 0);
        c.expect(d.action == RouteAction::Unicast && d.nextHop == 8, "a forager keeps its hop");
    }
    {
        Solo s;
        CallsBack seen;
        s.router.setObserver(&seen);
        relayPath(s, 1, 11);
        seen.on = CallsBack::On::Sent;
        seen.back = [&] { flush(s, 9); };
        const Decision d = s.router.onSwarm(Swarm{0, 9, 11, 1, 1, kEnergyUnset}, 8);
        c.expect(d.action == RouteAction::Unicast && d.nextHop == 0, "a swarm keeps its hop");
    }
    {
        Config config;
        config.scoutCacheSize = 1;
        Solo s(false, config);
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onForwardScout(ForwardScout{1, 0, 0, kEnergyUnset}, 0);
        seen.on = CallsBack::On::Sent;
        seen.back = [&] { s.router.onForwardScout(ForwardScout{2, 4, 0, kEnergyUnset}, 4); };
        const Decision d = s.router.onBackwardScout(BackwardScout{1, 0, 9, 11, 3, kEnergyUnset}, 8);
        c.expect(d.action == RouteAction::Unicast && d.nextHop == 0,
                 "a backward scout keeps its hop");
    }
    {
        Solo s(true);  // the sink, node 10
        CallsBack seen;
        std::vector<Decision> sent;
        s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
        const auto out = s.router.onForwardScout(ForwardScout{1, 0, 2, kEnergyUnset}, 5);
        const auto& b = std::get<BackwardScout>(*out.at(1).message);
        DataHeader h{0, b.sink, b.pathId, 2, kEnergyUnset};
        s.router.onData(h, 5);
        s.router.setObserver(&seen);
        seen.on = CallsBack::On::Sent;
        seen.back = [&] { s.router.onBackwardScout(b, 8); };
        s.timers.advance(1.0);
        c.expect(sent.size() == 1 && sent[0].nextHop == 5, "the sink's swarm keeps its hop");
    }
    {
        Config config;
        config.scoutSuppression = true;
        config.beaconTableSize = 1;
        Solo s(false, config);
        CallsBack seen;
        s.router.setObserver(&seen);
        s.router.onBeacon(Beacon{7, 9000}, 7);
        seen.on = CallsBack::On::Data;
        seen.back = [&] { s.router.onBeacon(Beacon{6, 9000}, 6); };
        const Decision d = s.router.onEvent().decision;
        c.expect(d.action == RouteAction::Unicast && d.nextHop == 7,
                 "a transit forager goes to the neighbour its header names");
    }
}

void TestForwardingExpiryIgnoresRefreshOrder(Checker& c) {
    Solo s;
    relayPath(s, 1, 11);  // A at t = 0
    s.clock.t = 1;
    relayPath(s, 2, 12);  // B at t = 1
    s.clock.t = 2;
    DataHeader a{0, 9, 11, 1, kEnergyUnset};
    s.router.onData(a, 0);  // A refreshed at t = 2
    s.clock.t = 31.5;       // B (t = 1) is past the 30 s lifetime, A (t = 2) is not
    DataHeader b{0, 9, 12, 1, kEnergyUnset};
    c.expect(s.router.onData(b, 0).action == RouteAction::Drop,
             "an expired entry behind a refreshed one is expired too");
    DataHeader a2{0, 9, 11, 1, kEnergyUnset};
    c.expect(s.router.onData(a2, 0).action == RouteAction::Unicast, "the refreshed entry lives");
}

void TestForwardingCapHoldsAfterLoopFlush(Checker& c) {
    Config config;
    config.forwardingTableSize = 2;
    Solo s(false, config);
    relayPath(s, 1, 11);                                                       // A
    relayPath(s, 2, 12);                                                       // B
    s.router.onBackwardScout(BackwardScout{2, 0, 9, 12, 3, kEnergyUnset}, 8);  // B flushed (loop)
    relayPath(s, 3, 13);                                                       // C
    relayPath(s, 4, 14);                                                       // D evicts A
    relayPath(s, 5, 15);  // E must evict a live entry, not B's stale key
    c.expect(s.router.forwardingEntries() <= 2,
             "the forwarding table keeps its cap after a loop flush (" +
                 std::to_string(s.router.forwardingEntries()) + " entries)");
}

void TestScoutRetriedWhileEventsWait(Checker& c) {
    Solo s;
    std::vector<Decision> sent;
    s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
    const auto first = s.router.onEvent().decision;
    c.expect(first.action == RouteAction::Broadcast, "the first event scouts");
    c.expect(s.router.onEvent().decision.action == RouteAction::Queue, "the second waits");
    s.timers.advance(Config{}.scoutTimeout + 0.01);
    c.expect(sent.size() == 1 && sent[0].action == RouteAction::Broadcast &&
                 std::holds_alternative<ForwardScout>(*sent[0].message),
             "with events waiting and no path, a new forward scout leaves after the timeout");
    if (!sent.empty() && sent[0].message) {
        c.expect(std::get<ForwardScout>(*sent[0].message).scoutId !=
                     std::get<ForwardScout>(*first.message).scoutId,
                 "as a new generation");
    }
    c.expect(s.router.queuedEvents() == 1, "the retry adds no event to the cache");
}

void TestNoScoutRetryWithoutWaitingEvents(Checker& c) {
    Solo s;
    std::vector<Decision> sent;
    s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
    s.router.onEvent();  // the scout carries the only event; nothing waits
    s.timers.advance(5.0);
    c.expect(sent.empty(), "no event waits: no retry");
}

void TestSinkSwarmGroupsBounded(Checker& c) {
    for (const bool cancellable : {true, false}) {
        const std::string which = cancellable ? "cancellable timers" : "schedule() only";
        Config config;
        config.forwardingTableSize = 2;
        Solo s(true, config);
        s.timers.cancellable = cancellable;
        std::vector<Decision> sent;
        s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
        for (std::uint32_t g = 1; g <= 20; ++g) {
            s.clock.t = 0.01 * g;  // all within one sink wait
            auto out = s.router.onForwardScout(ForwardScout{g, 0, 2, kEnergyUnset}, 5);
            if (out.size() < 2 || !out[1].message) continue;
            const auto& b = std::get<BackwardScout>(*out[1].message);
            DataHeader h{0, b.sink, b.pathId, 2, kEnergyUnset};
            s.router.onData(h, 5);
        }
        c.expect(s.router.waitingGroups() <= 2,
                 which + ": pending swarm groups follow the forwarding table's cap (" +
                     std::to_string(s.router.waitingGroups()) + ")");
        c.expect(s.timers.pending() <= 1, which + ": one swarm timer at a time (" +
                                              std::to_string(s.timers.pending()) + " pending)");
        s.timers.advance(1.0);
        c.expect(sent.size() == 2, which + ": the two surviving groups leave as swarms (" +
                                       std::to_string(sent.size()) + ")");
        c.expect(s.router.waitingGroups() == 0 && s.timers.pending() == 0,
                 which + ": nothing is left pending afterwards");
    }
}

void TestForgMeasuredFromLastReturn(Checker& c) {
    Net net(5, kLine, {4});
    net.event(0);
    net.run();
    net.event(0);  // forager 1: lost (the queue is cleared, never delivered)
    net.dropQueued();
    net.event(0);  // forager 2: arrives
    net.run();
    net.advance(0.6);  // forager 2 returns in a swarm; forager 1 stays out
    net.advance(1.3);  // past FORG from forager 1's send, within FORG of the return
    c.expect(net.at(0).paths().size() == 1,
             "a path that keeps returning foragers survives one lost forager");
    net.advance(1.7);  // past FORG from the last return, forager 1 still out
    c.expect(net.at(0).paths().empty(),
             "with no return for FORG while foragers are out, the path is removed");
}

void TestPathRemovalByDance(Checker& c) {
    // [SUF12] §4.5.2 with Config::pathRemovalByDance: DN_n is the path's
    // forager budget; at zero the path waits FORAGERWAIT for a swarm, then goes
    Config config;
    config.pathRemovalByDance = true;
    config.foragerTtl = 1000;  // only the dance rule removes the path here
    Net net(5, kLine, {4}, config);
    net.event(0);
    net.run();
    c.expect(net.at(0).paths().size() == 1 && net.at(0).paths()[0].foragersLeft == 10,
             "a new path has DN_n = 10 foragers");
    for (int i = 0; i < 3; ++i)
        net.event(0);
    net.dropQueued();  // three foragers lost
    net.timers.advance(1.2);
    c.expect(net.at(0).paths().size() == 1,
             "unreturned foragers past FORG do not remove a path that has foragers left");
    for (int i = 0; i < 7; ++i)
        c.expect(net.event(0).action == RouteAction::Unicast, "the budget's foragers go out");
    net.dropQueued();
    const int scouts = net.transmissions[Kind::ForwardScout];
    c.expect(net.event(0).action == RouteAction::Queue,
             "at DN zero the path is invalid: the event waits, no scout while it exists");
    c.expect(net.transmissions[Kind::ForwardScout] == scouts, "no forward scout yet");
    net.timers.advance(1.2 + config.foragerReturnWait + 0.01);
    c.expect(net.at(0).paths().empty(), "no swarm within FORAGERWAIT: the path is removed");
    c.expect(net.transmissions[Kind::ForwardScout] == scouts + 1,
             "every path broken and an event waiting: forward scouting starts");
}

void TestDanceBudgetRefilledBySwarm(Checker& c) {
    Config config;
    config.pathRemovalByDance = true;
    config.foragerTtl = 1000;
    Net net(5, kLine, {4}, config);
    net.event(0);
    net.run();
    for (int i = 0; i < 10; ++i)
        net.event(0);
    net.run();  // the foragers reach the sink and wait for their swarm
    c.expect(net.event(0).action == RouteAction::Queue, "the budget is spent: the event waits");
    net.at(0).setQueuedEvents(1);
    net.advance(net.clock.t + config.sinkSwarmWait + 0.01);
    const auto& paths = net.at(0).paths();
    c.expect(paths.size() == 1 && paths[0].foragersLeft == paths[0].dance && paths[0].dance > 0,
             "the returning swarm refills the budget with eq. (2)'s DN_n");
    c.expect(net.routeReady[0] == 1, "and releases the waiting event");
    net.advance(net.clock.t + config.foragerReturnWait + 0.5);
    c.expect(net.at(0).paths().size() == 1, "a refilled path is not removed");
}

void TestRhoUnchangedByDanceRemoval(Checker& c) {
    // the switch changes only when a path is valid: eq. (3)'s split over the
    // same dance numbers is the same, forager by forager
    auto hops = [](bool on) {
        Config config;
        config.pathRemovalByDance = on;
        config.foragerTtl = 1000;
        Net net(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}}, {3}, config);
        net.energies[1]->level = 0.9;  // DN 9
        net.energies[2]->level = 0.3;  // DN 3: 12 foragers cover a window of 10
        net.event(0);
        net.run();
        std::vector<NodeAddress> next;
        for (int i = 0; i < 10; ++i)
            next.push_back(net.event(0).nextHop);
        return next;
    };
    const auto off = hops(false);
    const auto on = hops(true);
    int toRich = 0;
    for (NodeAddress n : on)
        toRich += n == 1 ? 1 : 0;
    c.expect(off == on, "the same next hops with the switch on and off");
    c.expect(toRich == 8, "M * rho: 7.5 : 2.5, the tied remainder to the older path (" +
                              std::to_string(toRich) + " of 10 on the richer path)");
}

void TestScoutSuppressionAndTransit(Checker& c) {
    // [SUF12] §4.2.3, §4.3: 0 scouts; its neighbour 1 holds back, takes 0's
    // beacon and sends its events to 0 as transit foragers. Sink 3.
    const std::vector<std::pair<int, int>> links{{0, 1}, {0, 2}, {1, 2}, {2, 3}};
    Config config;
    config.scoutSuppression = true;
    config.foragerTtl = 1000;
    Net net(4, links, {3}, config);
    net.event(0);
    net.run(1);  // node 1 hears 0's forward scout first, one hop from its source
    const int scouts = net.transmissions[Kind::ForwardScout];
    c.expect(net.event(1).action == RouteAction::Queue,
             "a neighbour of a scouting source holds its event instead of scouting");
    net.run();
    c.expect(net.transmissions[Kind::ForwardScout] > scouts, "0's discovery goes on");
    c.expect(net.transmissions[Kind::Beacon] == 1, "the source beacons once its path is found");
    c.expect(net.at(1).beaconEntries() == 1 && net.routeReady[1] == 1,
             "the neighbour keeps the beacon and releases its held event");
    const int scoutsBefore = net.transmissions[Kind::ForwardScout];
    const int delivered = net.delivered[3];
    net.at(1).setQueuedEvents(0);
    const Decision d = net.event(1);
    c.expect(d.action == RouteAction::Unicast && d.nextHop == 0 && d.message &&
                 std::get<DataHeader>(*d.message).pathId == kTransitPathId,
             "the event goes to the beaconing source as a transit forager");
    net.run();
    c.expect(net.transitReceived[0] == 1, "the source takes the transit forager");
    c.expect(net.delivered[3] == delivered + 1, "and its packer carries the event to the sink");
    c.expect(net.transmissions[Kind::ForwardScout] == scoutsBefore,
             "no parallel scouting from the neighbour");
    c.expect(net.at(1).paths().empty(), "the neighbour holds no path of its own");
}

void TestSuppressionWaitEnds(Checker& c) {
    Config config;
    config.scoutSuppression = true;
    Solo s(false, config);
    std::vector<Decision> sent;
    s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
    s.router.onForwardScout(ForwardScout{1, 5, 0, kEnergyUnset}, 5);  // straight from source 5
    c.expect(s.router.onEvent().decision.action == RouteAction::Queue,
             "within the suppression wait the event is held, not scouted");
    s.timers.advance(config.suppressionWait + 0.01);
    c.expect(sent.size() == 1 && sent[0].action == RouteAction::Broadcast &&
                 std::holds_alternative<ForwardScout>(*sent[0].message),
             "no beacon in the wait: the node scouts for its held events");
    // a node already scouting holds its retry while a neighbour's wait runs
    Solo r(false, config);
    std::vector<Decision> retries;
    r.router.setControlSink([&](const Decision& d) { retries.push_back(d); });
    r.router.onEvent();  // its own scout at t = 0; the retry is due at the scout timeout
    r.clock.t = 0.5;
    r.router.onForwardScout(ForwardScout{1, 5, 0, kEnergyUnset}, 5);  // the wait ends at 1.5
    r.router.onEvent();                                               // held
    r.timers.advance(config.scoutTimeout + 0.2);
    c.expect(retries.empty(), "no retry scout inside the suppression wait");
    r.timers.advance(0.5 + config.suppressionWait + 0.01);
    c.expect(retries.size() == 1,
             "the wait ends with no beacon: one scout (" + std::to_string(retries.size()) + ")");
    Solo far(false, config);
    far.router.onForwardScout(ForwardScout{1, 5, 1, kEnergyUnset}, 6);  // two hops from 5
    c.expect(far.router.onEvent().decision.action == RouteAction::Broadcast,
             "a scout relayed from further away does not suppress");
    Solo off;
    off.router.onForwardScout(ForwardScout{1, 5, 0, kEnergyUnset}, 5);
    c.expect(off.router.onEvent().decision.action == RouteAction::Broadcast,
             "switch off: a neighbour's scout changes nothing");
}

void TestBeaconChoiceAndBounds(Checker& c) {
    Config config;
    config.scoutSuppression = true;
    config.beaconTableSize = 2;
    Solo s(false, config);
    s.router.onBeacon(Beacon{7, 3000}, 7);
    s.router.onBeacon(Beacon{8, 9000}, 8);
    s.router.onBeacon(Beacon{9, 5000}, 9);
    c.expect(s.router.beaconEntries() == 2, "the beacon table keeps its cap (rule 7)");
    const auto d = s.router.onEvent().decision;
    c.expect(d.action == RouteAction::Unicast && d.nextHop == 8,
             "the beacon with the highest remaining energy is the sink (" +
                 std::to_string(d.nextHop) + ")");
    DataHeader transit{3, 10, kTransitPathId, 1, kEnergyUnset};
    const auto t = s.router.onData(transit, 3);
    c.expect(t.action == RouteAction::Broadcast && t.message &&
                 std::holds_alternative<ForwardScout>(*t.message),
             "a transit event never leaves on another beacon: this node scouts for it");
    const auto held = s.router.onTransitEvent().decision;
    c.expect(held.action != RouteAction::Unicast,
             "a held transit event, offered again, does not leave on a beacon either");
    Config zero = config;
    zero.beaconTableSize = 0;
    Solo z(false, zero);
    z.router.onBeacon(Beacon{7, 3000}, 7);
    z.router.onBeacon(Beacon{8, 9000}, 8);
    c.expect(z.router.beaconEntries() == 1, "a beacon table size of 0 reads as 1, as other caps");
    s.clock.t = config.beaconLifetime + 1;
    s.router.onBeacon(Beacon{9, 5000}, 9);  // refreshed; 8 is stale
    const auto e = s.router.onEvent().decision;
    c.expect(e.action == RouteAction::Unicast && e.nextHop == 9, "a stale beacon is not used");

    Solo off;
    off.router.onBeacon(Beacon{8, 9000}, 8);
    c.expect(off.router.beaconEntries() == 0 &&
                 off.router.onEvent().decision.action == RouteAction::Broadcast,
             "switch off: beacons are ignored");
    Net net(5, kLine, {4});
    net.event(0);
    net.run();
    c.expect(net.transmissions[Kind::Beacon] == 0, "switch off: no beacon is sent");
}

void TestTimersFireOnARoundingScheduler(Checker& c) {
    // ns-3 keeps time in integer nanoseconds (#92): a timer can fire a
    // fraction of a nanosecond before the double deadline the core computed.
    constexpr Time kNs = 1e-9;
    int swarmOverruns = 0;
    int swarmsMissing = 0;
    int retryOverruns = 0;
    int retriesMissing = 0;
    for (int i = 0; i < 2000; ++i) {
        // arrival times on the nanosecond grid, as a simulator's clock reads
        const Time t = std::round((1.0 + i * 0.001234567) / kNs) / 1e9;
        for (const Time wait : {0.5, 0.3, 0.7, 0.1}) {
            // the sink: one forager waits sinkSwarmWait for its swarm
            Config config;
            config.sinkSwarmWait = wait;
            Solo s(true, config);
            s.timers.quantum = kNs;
            s.timers.runLimit = 50;
            std::vector<Decision> sent;
            s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
            s.clock.t = t;
            auto out = s.router.onForwardScout(ForwardScout{1, 0, 2, kEnergyUnset}, 5);
            if (out.size() < 2 || !out[1].message) continue;
            const auto& b = std::get<BackwardScout>(*out[1].message);
            DataHeader h{0, b.sink, b.pathId, 2, kEnergyUnset};
            s.router.onData(h, 5);
            s.timers.advance(t + 1.0);
            if (s.timers.overran) ++swarmOverruns;
            if (sent.size() != 1) ++swarmsMissing;
        }
        {
            // the source: an event waits, the forward scout is retried
            Solo s;
            s.timers.quantum = kNs;
            s.timers.runLimit = 50;
            std::vector<Decision> sent;
            s.router.setControlSink([&](const Decision& d) { sent.push_back(d); });
            s.clock.t = t;
            s.router.onEvent();  // the scout, carrying this event
            s.router.onEvent();  // waits
            s.timers.advance(t + Config{}.scoutTimeout + 0.5);
            if (s.timers.overran) ++retryOverruns;
            if (sent.size() != 1) ++retriesMissing;
        }
    }
    c.expect(swarmOverruns == 0, "the swarm timer never re-fires without the clock moving (" +
                                     std::to_string(swarmOverruns) + " livelocks)");
    c.expect(swarmsMissing == 0,
             "every waiting forager leaves in its swarm (" + std::to_string(swarmsMissing) + ")");
    c.expect(retryOverruns == 0, "the retry timer never re-fires without the clock moving (" +
                                     std::to_string(retryOverruns) + " livelocks)");
    c.expect(retriesMissing == 0,
             "the retry scout leaves after the timeout (" + std::to_string(retriesMissing) + ")");
}

}  // namespace beesensor::core::test
