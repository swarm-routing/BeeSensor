// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// The list every runner walks.
#include "beesensor-core-tests.h"

#include <array>

namespace beesensor::core::test {

namespace {

constexpr std::array<NamedTest, 39> kTests{{
    {"skeleton: version() is the package's", TestVersionIsThePackages},
    {"skeleton: swarm-core's energy port is reachable", TestSwarmCoreReachable},
    {"wire: roundtrip, sizes, little-endian", TestWireRoundtrip},
    {"wire: the decoder fails closed", TestWireFailsClosed},
    {"wire: seeded fuzz", TestWireFuzz},
    {"wire: energy units", TestEnergyUnits},
    {"packer: a forward scout, then the event cache, then drop", TestPackerLaunchesScoutThenQueues},
    {"forward scout: within HL always, beyond with Pi; duplicates dropped",
     TestForwardScoutRebroadcastRule},
    {"forward scout: a better replica takes over the previous hop (eq. 1)",
     TestScoutReplicaKeepsTheBetterPreviousHop},
    {"sink: delivers once, one backward scout per neighbour", TestSinkAnswersEachNeighbour},
    {"backward scout: node-disjoint and loop-free", TestBackwardScoutDisjointAndLoopFree},
    {"line: discovery, foragers, swarm", TestLineEndToEnd},
    {"packer: events waiting for discovery are released", TestEventsQueuedDuringDiscoveryReleased},
    {"maintenance: unreturned foragers past FORG remove the path", TestPathLostWithoutSwarm},
    {"maintenance: an idle path expires after the forager TTL", TestIdlePathExpires},
    {"maintenance: every forgotten path is reported as removed", TestForgottenPathsAreReported},
    {"observer: a call back from a path's report is tolerated", TestObserverMayCallBackOnPaths},
    {"observer: a call back from a send's report is tolerated",
     TestObserverMayCallBackOnForwarding},
    {"diamond: two node-disjoint paths", TestDisjointPathsOnDiamond},
    {"choice: stochastic, split by dance number", TestStochasticChoiceByReward},
    {"choice: dance number (eq. 2), next hop by eq. 3", TestChoiceByDanceNumber},
    {"choice: the path cap and the pL floor compare dance numbers", TestPathRetentionByDanceNumber},
    {"choice: a window of M foragers split by rho, refreshed on return", TestForagerWindowSplit},
    {"swarm: a path below pL is dropped when a better one exists", TestEnergyFloorDropsPath},
    {"bounds: the scout cache keeps its cap", TestTablesAreBounded},
    {"determinism: a fixed seed repeats", TestDeterminism},
    {"forwarding: expiry is not blocked by a refreshed entry",
     TestForwardingExpiryIgnoresRefreshOrder},
    {"forwarding: the cap holds after a loop flush", TestForwardingCapHoldsAfterLoopFlush},
    {"scouting: retried on a timer while events wait", TestScoutRetriedWhileEventsWait},
    {"scouting: no retry when no event waits", TestNoScoutRetryWithoutWaitingEvents},
    {"sink: pending swarm groups and their timers are bounded", TestSinkSwarmGroupsBounded},
    {"maintenance: FORG runs from the last return", TestForgMeasuredFromLastReturn},
    {"timers: no livelock on a scheduler that rounds deadlines",
     TestTimersFireOnARoundingScheduler},
    {"maintenance (switch): a path is removed FORAGERWAIT after its dance number is spent",
     TestPathRemovalByDance},
    {"maintenance (switch): a returning swarm refills the dance number",
     TestDanceBudgetRefilledBySwarm},
    {"maintenance (switch): rho (eq. 3) is unchanged by the switch",
     TestRhoUnchangedByDanceRemoval},
    {"suppression (switch): a neighbour holds back, then sends transit foragers on a beacon",
     TestScoutSuppressionAndTransit},
    {"suppression (switch): the wait ends in the node's own scout", TestSuppressionWaitEnds},
    {"suppression (switch): the highest-energy beacon, bounded, no transit loop",
     TestBeaconChoiceAndBounds},
}};

}  // namespace

std::span<const NamedTest> AllTests() {
    return kTests;
}

}  // namespace beesensor::core::test
