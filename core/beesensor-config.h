// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// BeeSensor's protocol constants. Each default cites its row of
// docs/fidelity.md ("Parameters"): every one is a repo choice, since [SUF12]
// (https://doi.org/10.1016/j.ins.2012.02.024) names these quantities but gives
// no values. Times are in seconds.
#ifndef BEESENSOR_CONFIG_H
#define BEESENSOR_CONFIG_H

#include <cstddef>
#include <cstdint>

namespace beesensor::core {

struct Config {
    /// HL: a node at most this many hops from the source rebroadcasts a
    /// forward scout unconditionally (fidelity.md, Parameters: HL).
    std::uint8_t unconditionalHops = 2;
    /// Pi: rebroadcast probability beyond HL (fidelity.md, Parameters: Pi).
    double rebroadcastProbability = 0.5;
    /// pL: a path whose least residual energy falls below this is dropped when
    /// a better path exists (fidelity.md, Parameters: pL).
    double energyFloor = 0.1;
    /// beta: the dance-number constant of [SUF12] eq. (2). 1, a full battery
    /// (E_max in residual fractions), makes |beta - (E_max - E)| the path's
    /// least residual energy E (fidelity.md, Parameters: beta, gamma).
    double danceBeta = 1.0;
    /// gamma: the dance-number divisor of [SUF12] eq. (2); a full path with no
    /// event waiting dances 1 / gamma (fidelity.md, Parameters: beta, gamma).
    double danceGamma = 0.1;
    /// M: foragers are spread over a window of this many events in proportion
    /// to the paths' rho ([SUF12] §4.3); the split is recomputed after every M
    /// foragers and when a swarm returns (fidelity.md, Parameters: M).
    std::uint32_t foragerWindow = 10;
    /// FORG: how long sent foragers may stay unreturned before their path is
    /// removed (fidelity.md, Parameters: FORG).
    double foragerReturnWait = 1.0;
    /// Path removal by dance number ([SUF12] §4.5.2; fidelity.md, Mechanisms:
    /// path maintenance). Off (v0): a path is removed when its foragers stay
    /// unreturned for FORG. On: DN_n is the path's forager budget, each
    /// forager sent spends one and a returning swarm refills it (eq. (2)); a
    /// path at zero is not chosen, and is removed when no swarm returns
    /// within FORG. Default off (CONTRIBUTING invariant 9), for an A/B.
    bool pathRemovalByDance = false;
    /// Suppression of parallel scouting and transit foragers ([SUF12] §4.2.3,
    /// §4.3; fidelity.md, Mechanisms): a node with no path that hears a
    /// forward scout straight from its source defers its own scouting and
    /// holds its events; a source that finds a path broadcasts a Beacon with
    /// its residual energy, and its path-less neighbours send their events to
    /// the highest-energy beacon as transit foragers, which that source sends
    /// on as its own. Default off (CONTRIBUTING invariant 9), for an A/B.
    bool scoutSuppression = false;
    /// How long a node defers its own scouting after hearing a neighbour's
    /// forward scout (fidelity.md, Parameters: suppression wait).
    double suppressionWait = 1.0;
    /// How long a heard beacon stays usable (fidelity.md, Parameters: beacon
    /// lifetime).
    double beaconLifetime = 10.0;
    /// Beacons kept, the oldest evicted first (fidelity.md, Parameters: table
    /// caps); golden rule 7. Read as at least 1, as the other caps.
    std::size_t beaconTableSize = 8;
    /// How long foragers wait at the sink before travelling back as one swarm
    /// (fidelity.md, Parameters: forager wait at the sink).
    double sinkSwarmWait = 0.5;
    /// Forager TTL: a path with no forager sent or returned for this long
    /// expires (fidelity.md, Parameters: forager TTL).
    double foragerTtl = 10.0;
    /// Forwarding-entry lifetime at the sink and intermediate nodes, refreshed
    /// by every forager and swarm (fidelity.md, Parameters: forwarding-entry
    /// lifetime).
    double forwardingLifetime = 30.0;
    /// A new forward scout may replace an unanswered one after this long
    /// (fidelity.md, Parameters: scout timeout).
    double scoutTimeout = 1.0;
    /// Events held at the source while a route is searched for (fidelity.md,
    /// Parameters: event cache size); golden rule 7.
    std::size_t eventCacheSize = 64;
    /// Node-disjoint paths kept per sink at the source; also the most paths a
    /// sink opens per scout generation (fidelity.md, Parameters: paths kept).
    std::size_t maxPaths = 4;
    /// Scout-cache and forwarding-table capacities, oldest evicted first
    /// (fidelity.md, Parameters: table caps); golden rule 7.
    std::size_t scoutCacheSize = 256;
    std::size_t forwardingTableSize = 256;
};

}  // namespace beesensor::core

#endif  // BEESENSOR_CONFIG_H
