// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
//
// BeeSensor's per-node state and decisions, v0 (docs/fidelity.md, built from
// public secondary sources; swarm-routing/.github#881). Ports in, decisions
// out: no simulator header (golden rule 11). The adapter hands every received
// BeeSensor packet to the matching on*() call and carries out what comes back.
//
// The agents, as the sheet's Mechanisms rows name them:
//   packer        onEvent(): an event finds a forager (a path) or waits;
//   forward scout broadcast from a source with no path, rebroadcast within HL
//                 hops, beyond with probability Pi; the first copy to reach a
//                 sink delivers its event;
//   backward scout the sink's answer, one per neighbour the scout arrived
//                 from (up to maxPaths), building node-disjoint paths back;
//   forager       a DataHeader on point-to-point forwarding entries;
//   swarm         the foragers that reached the sink, returned together after
//                 sinkSwarmWait; at the source they keep their path alive.
#ifndef BEESENSOR_ROUTER_H
#define BEESENSOR_ROUTER_H

#include "beesensor-config.h"
#include "beesensor-wire.h"
#include "swarm-observer.h"
#include "swarm-ports.h"
#include "swarm-route-decision.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace beesensor::core {

using swarm::core::RouteAction;
using swarm::core::Time;
using Decision = swarm::core::RouteDecision<Message>;

/// What onEvent() decided for one event at the source.
struct EventDecision {
    /// Unicast: send the event behind `message` (a DataHeader) to `nextHop`.
    /// Broadcast: send the event in the payload of `message` (a ForwardScout).
    /// Queue: hold the event; routeReady fires when a path exists.
    /// Drop: the event cache is full.
    Decision decision;
};

/// A path as the source keeps it (the routing table).
struct Path {
    NodeAddress sink = swarm::core::kInvalidAddress;
    std::uint32_t pathId = 0;
    NodeAddress nextHop = swarm::core::kInvalidAddress;
    std::uint8_t hops = 0;
    std::uint16_t energy = kEnergyUnset;
    /// DN_n, the path's dance number ([SUF12] eq. (2)): set by the backward
    /// scout, recomputed by every swarm that returns.
    std::uint32_t dance = 0;
    /// Foragers this path still takes in the current window of M events
    /// ([SUF12] §4.3): its share M * rho, rounded by largest remainder.
    std::uint32_t quota = 0;
    std::uint32_t outstanding = 0;  ///< foragers sent, not yet back
    /// When FORG starts counting: the first send while none was out, then each
    /// swarm's arrival. A path that keeps returning foragers survives a lost
    /// one; one with foragers out and no return for FORG is removed.
    Time oldestOutstanding = 0;
    Time lastActive = 0;  ///< last forager sent or returned
    /// Config::pathRemovalByDance only: the foragers the path has left, DN_n
    /// at its last computation less those sent since ([SUF12] §4.5.2); at
    /// zero the path is not chosen.
    std::uint32_t foragersLeft = 0;
    /// When foragersLeft reached zero: FORAGERWAIT counts from here.
    Time danceZeroAt = 0;
};

/// The reward of [SUF12] eq. (1), R = E/H (fidelity.md, Parameters: reward of
/// a scout copy): least residual energy (wire units; unset reads as 1) over hop
/// count (at least 1).
double reward(std::uint16_t energy, std::uint8_t hops);
inline double reward(const Path& p) {
    return reward(p.energy, p.hops);
}

/// The dance number of [SUF12] eq. (2), DN = ceil(|beta - (E_max - E)| / gamma
/// * alpha(e)), for a path whose least residual energy is `energy` (wire units;
/// unset reads as 1) while `waiting` events wait at the source. E_max is 1, a
/// full battery; alpha(e) = 1 + e (fidelity.md, Parameters: dance number,
/// alpha(e), E_max). Capped at 0xFFFF.
std::uint32_t danceNumber(std::uint16_t energy, std::size_t waiting, const Config& config);

class Router {
public:
    /// Called with a control message the router sends on its own (a swarm
    /// leaving the sink).
    using ControlSink = std::function<void(const Decision&)>;
    /// Called at the source when a path appears while events wait.
    using RouteReady = std::function<void()>;

    Router(NodeAddress self, bool isSink, const Config& config, swarm::core::IClock& clock,
           swarm::core::IRng& rng, swarm::core::ITimerScheduler& timers,
           const swarm::core::IEnergy* energy = nullptr);
    Router(const Router&) = delete;
    Router& operator=(const Router&) = delete;

    void setControlSink(ControlSink sink) { controlSink_ = std::move(sink); }
    void setRouteReady(RouteReady ready) { routeReady_ = std::move(ready); }
    /// An optional observer (not owned); nullptr removes it. It must not call
    /// this router from a report, not even to read; the router tolerates it: a
    /// path it names is already added or removed.
    void setObserver(swarm::core::IRouterObserver* observer) { observer_ = observer; }

    /// The packer: one event generated at this node.
    EventDecision onEvent();
    /// The packer for an event a transit forager brought ([SUF12] §4.3), as
    /// onData does for it: it never leaves on a beacon (one transit hop). The
    /// host calls it again for such an event it held (Queue).
    EventDecision onTransitEvent() { return pack(true); }
    /// A forward scout from neighbour `from`. A sink returns Deliver (for the
    /// first copy of a generation) and/or Unicast backward scouts.
    std::vector<Decision> onForwardScout(const ForwardScout& scout, NodeAddress from);
    Decision onBackwardScout(const BackwardScout& scout, NodeAddress from);
    /// A forager from `from`; `header` is updated in place (hops, energy).
    /// A transit forager for this node (isTransit) is an event handed to its
    /// packer ([SUF12] §4.3): the packer's decision comes back, a forager
    /// (Unicast, its own DataHeader), a forward scout carrying it (Broadcast),
    /// Queue (the host holds it as this node's own event) or Drop.
    Decision onData(DataHeader& header, NodeAddress from);
    Decision onSwarm(const Swarm& swarm, NodeAddress from);
    /// A neighbour's beacon ([SUF12] §4.2.3); Config::scoutSuppression only.
    Decision onBeacon(const Beacon& beacon, NodeAddress from);
    /// A transit forager whose sink is this node.
    bool isTransit(const DataHeader& h) const {
        return h.pathId == kTransitPathId && h.sink == self_;
    }
    /// Beacons kept (at most beaconTableSize, read as at least 1).
    std::size_t beaconEntries() const { return beacons_.size(); }

    NodeAddress self() const { return self_; }
    bool isSink() const { return isSink_; }
    /// The source's live paths, after expiring the stale ones.
    const std::vector<Path>& paths();
    /// Forgets every path and reports each as removed: the host calls it when
    /// the node goes down, before it drops the router.
    void forgetPaths();
    std::size_t forwardingEntries() const { return forwarding_.size(); }
    std::size_t scoutCacheEntries() const { return scoutCache_.size(); }
    std::size_t queuedEvents() const { return queuedEvents_; }
    /// The events the host still holds for this router. The host owns the
    /// queue (golden rule 11) and may drop held events on its own (age,
    /// overflow, the node going down); it reports what is left, so the event
    /// cache admits up to eventCacheSize live events, not counts the lost.
    void setQueuedEvents(std::size_t n) { queuedEvents_ = n; }
    /// Forager groups waiting at this sink for their swarm.
    std::size_t waitingGroups() const { return waiting_.size(); }
    bool searching() const { return searching_; }

private:
    struct ScoutEntry {
        NodeAddress prevHop = swarm::core::kInvalidAddress;
        Time at = 0;
        bool answered = false;  ///< a backward scout of this generation passed
        /// The first copy was rebroadcast ([SUF12] §4.2.1's rebroadcast flag);
        /// if not, every later copy is killed unread.
        bool rebroadcast = false;
        /// R of [SUF12] eq. (1) for the copy prevHop names: the least residual
        /// energy back to the source over its hops.
        double reward = 0;
        /// Hops back to the source: of the first copy, and of the copy
        /// prevHop names; a backward scout's path length is corrected by
        /// their difference when a shorter replica took over.
        std::uint8_t firstHops = 0;
        std::uint8_t hops = 0;
    };
    struct SinkGeneration {
        std::vector<NodeAddress> neighbours;  ///< one backward scout each
    };
    struct Forwarding {
        NodeAddress nextHop = swarm::core::kInvalidAddress;  ///< towards the sink
        NodeAddress prevHop = swarm::core::kInvalidAddress;  ///< towards the source
        Time at = 0;
    };
    struct Waiting {
        Time due = 0;  ///< when the swarm leaves: the first forager's arrival + sinkSwarmWait
        NodeAddress source = swarm::core::kInvalidAddress;
        std::uint16_t foragers = 0;
        std::uint8_t hops = 0;
        std::uint16_t energy = kEnergyUnset;
    };
    struct BeaconEntry {
        NodeAddress node = swarm::core::kInvalidAddress;
        std::uint16_t energy = kEnergyUnset;
        Time at = 0;
    };
    using GenKey = std::pair<NodeAddress, std::uint32_t>;   // (source, scoutId)
    using PathKey = std::pair<NodeAddress, std::uint32_t>;  // (sink, pathId)

    Time now() const { return clock_.now(); }
    std::uint16_t ownEnergy() const;
    void expire();
    void expirePaths();
    /// Removes the paths `gone` is true for, then reports them.
    template <typename Predicate> void removePaths(Predicate gone);
    void reportRemoved();
    void addPath(const Path& p);
    Path* choosePath();
    /// Splits a new window of M foragers across the paths by rho ([SUF12] §4.3).
    void refreshWindow();
    ForwardScout newScout();
    void rememberScout(const GenKey& key, NodeAddress from);
    void addForwarding(const PathKey& key, const Forwarding& f);
    /// Erases a forwarding entry with the sink's foragers waiting on it;
    /// returns the next entry.
    std::map<PathKey, Forwarding>::iterator
    eraseForwarding(std::map<PathKey, Forwarding>::iterator it);
    void armRetry();
    void onRetry();
    void sendSwarm(PathKey key);
    void armSwarmTimer();
    void onSwarmTimer();
    /// Config::pathRemovalByDance: whether the path may take a forager.
    bool usable(const Path& p) const { return !config_.pathRemovalByDance || p.foragersLeft > 0; }
    /// Sets a path's forager budget to its dance number ([SUF12] §4.5.2).
    void refill(Path& p);
    void spend(Path& p);
    void armDanceTimer();
    void onDanceTimer();
    /// The packer; `transit` is an event a transit forager brought, which
    /// never leaves on another beacon (no transit loop).
    EventDecision pack(bool transit);
    /// The live beacon with the most residual energy, or nullptr.
    const BeaconEntry* bestBeacon();
    void armDeferTimer();
    void onDeferTimer();
    void sent(Kind kind, bool broadcast);
    void received(Kind kind);

    NodeAddress self_;
    bool isSink_;
    Config config_;
    swarm::core::IClock& clock_;
    swarm::core::IRng& rng_;
    swarm::core::ITimerScheduler& timers_;
    const swarm::core::IEnergy* energy_;
    swarm::core::IRouterObserver* observer_ = nullptr;
    ControlSink controlSink_;
    RouteReady routeReady_;

    // source
    std::vector<Path> paths_;  ///< at most config_.maxPaths
    /// (sink, next hop) of paths removed and not yet reported; empty between calls.
    std::deque<std::pair<NodeAddress, NodeAddress>> removed_;
    /// The window's split is out of date: a path came or went, or a swarm
    /// returned ([SUF12] §4.3); the next forager starts a new window.
    bool windowStale_ = true;
    std::uint32_t nextScoutId_ = 1;
    bool searching_ = false;
    Time searchStarted_ = 0;
    std::size_t queuedEvents_ = 0;
    bool retryArmed_ = false;       ///< one scout-retry timer at a time
    Time retryDue_ = 0;             ///< the search timeout the retry timer was armed for
    bool swarmTimerArmed_ = false;  ///< one swarm timer at a time, for every waiting group
    Time swarmDue_ = 0;             ///< the departure the swarm timer was armed for
    bool danceTimerArmed_ = false;  ///< one FORAGERWAIT timer at a time, for every spent path
    Time danceDue_ = 0;             ///< the removal the FORAGERWAIT timer was armed for
    // Config::scoutSuppression
    std::vector<BeaconEntry> beacons_;  ///< at most config_.beaconTableSize, oldest first
    Time deferUntil_ = 0;               ///< own scouting deferred until then
    bool deferring_ = false;            ///< a neighbour's forward scout was heard
    bool deferTimerArmed_ = false;      ///< one deferral timer at a time
    Time deferDue_ = 0;                 ///< the deferral end the timer was armed for
    // every node
    std::map<GenKey, ScoutEntry> scoutCache_;
    std::deque<GenKey> scoutOrder_;
    std::map<PathKey, Forwarding> forwarding_;  ///< at most forwardingTableSize
    // sink
    std::uint32_t nextPathId_ = 1;
    std::map<GenKey, SinkGeneration> sinkGenerations_;
    std::deque<GenKey> sinkGenerationOrder_;
    std::map<PathKey, Waiting> waiting_;
};

/// The observer's names for the kind bytes.
const char* kindName(std::uint8_t kind);

}  // namespace beesensor::core

#endif  // BEESENSOR_ROUTER_H
