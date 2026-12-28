// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#include "beesensor-router.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace beesensor::core {

namespace {

constexpr std::array<swarm::core::KindName, 5> kKindNames{{
    {static_cast<std::uint8_t>(Kind::ForwardScout), "FSCOUT"},
    {static_cast<std::uint8_t>(Kind::BackwardScout), "BSCOUT"},
    {static_cast<std::uint8_t>(Kind::Swarm), "SWARM"},
    {static_cast<std::uint8_t>(Kind::Data), "FORAGER"},
    {static_cast<std::uint8_t>(Kind::Beacon), "BEACON"},
}};

std::uint8_t incremented(std::uint8_t hops) {
    return hops == 0xFF ? hops : static_cast<std::uint8_t>(hops + 1);
}

}  // namespace

const char* kindName(std::uint8_t kind) {
    return swarm::core::findKindName(kKindNames, kind);
}

double reward(std::uint16_t energy, std::uint8_t hops) {
    return energyFromWire(energy) / std::max<double>(1.0, hops);
}

std::uint32_t danceNumber(std::uint16_t energy, std::size_t waiting, const Config& config) {
    constexpr double kEmax = 1.0;    // a full battery, in IEnergy's residual fraction
    constexpr double kCap = 0xFFFF;  // bounded, whatever beta and gamma are
    constexpr double kSlack = 1e-9;  // 0.9 / 0.1 is 9.000000000000002 in doubles
    if (!(config.danceGamma > 0)) return 0;
    const double alpha = 1.0 + static_cast<double>(waiting);
    const double x =
        std::abs(config.danceBeta - (kEmax - energyFromWire(energy))) / config.danceGamma * alpha;
    if (!(x > kSlack)) return 0;
    return static_cast<std::uint32_t>(std::min(kCap, std::ceil(x - kSlack)));
}

Router::Router(NodeAddress self, bool isSink, const Config& config, swarm::core::IClock& clock,
               swarm::core::IRng& rng, swarm::core::ITimerScheduler& timers,
               const swarm::core::IEnergy* energy)
    : self_(self), isSink_(isSink), config_(config), clock_(clock), rng_(rng), timers_(timers),
      energy_(energy) {
    config_.maxPaths = std::max<std::size_t>(1, config_.maxPaths);
    config_.scoutCacheSize = std::max<std::size_t>(1, config_.scoutCacheSize);
    config_.forwardingTableSize = std::max<std::size_t>(1, config_.forwardingTableSize);
    config_.beaconTableSize = std::max<std::size_t>(1, config_.beaconTableSize);
}

std::uint16_t Router::ownEnergy() const {
    return energy_ ? energyToWire(energy_->residualEnergyFraction()) : kEnergyUnset;
}

void Router::sent(Kind kind, bool broadcast) {
    if (observer_) observer_->onControlSent(static_cast<std::uint8_t>(kind), broadcast, 0);
}

void Router::received(Kind kind) {
    if (observer_) observer_->onControlReceived(static_cast<std::uint8_t>(kind), 0);
}

// ---- expiry (fidelity.md: path maintenance; forager TTL; entry lifetime) ----

template <typename Predicate> void Router::removePaths(Predicate gone) {
    const std::size_t erased = std::erase_if(paths_, [&](const Path& p) {
        if (!gone(p)) return false;
        removed_.emplace_back(p.sink, p.nextHop);
        return true;
    });
    if (erased == 0) return;
    windowStale_ = true;
    reportRemoved();
}

// An observer may call back into the router and remove more paths: each entry
// is taken out before it is told, so whichever call reports it, in order, does
// so once, and a node taken down half way still reports the rest.
void Router::reportRemoved() {
    while (!removed_.empty()) {
        const auto [sink, nextHop] = removed_.front();
        removed_.pop_front();
        if (observer_) observer_->onRouteChanged(sink, nextHop, false);
    }
}

void Router::expirePaths() {
    const Time t = now();
    removePaths([&](const Path& p) {
        // [SUF12] §4.5.2 with Config::pathRemovalByDance: no forager left
        // and none returned for FORAGERWAIT; v0: foragers out, none back
        const bool lost =
            config_.pathRemovalByDance
                ? p.foragersLeft == 0 && t - p.danceZeroAt > config_.foragerReturnWait
                : p.outstanding > 0 && t - p.oldestOutstanding > config_.foragerReturnWait;
        const bool idle = t - p.lastActive > config_.foragerTtl;
        return lost || idle;
    });
}

void Router::forgetPaths() {
    for (const Path& p : paths_)
        removed_.emplace_back(p.sink, p.nextHop);
    paths_.clear();  // first: an observer that reads paths() finds none
    windowStale_ = true;
    reportRemoved();
}

void Router::expire() {
    expirePaths();
    const Time t = now();
    // every entry is checked: a refresh moves an entry's time, not its place
    for (auto it = forwarding_.begin(); it != forwarding_.end();) {
        if (t - it->second.at > config_.forwardingLifetime) {
            it = eraseForwarding(it);
        } else {
            ++it;
        }
    }
    while (!scoutOrder_.empty()) {
        auto it = scoutCache_.find(scoutOrder_.front());
        if (it != scoutCache_.end() && t - it->second.at <= config_.forwardingLifetime) break;
        if (it != scoutCache_.end()) scoutCache_.erase(it);
        scoutOrder_.pop_front();
    }
}

const std::vector<Path>& Router::paths() {
    expirePaths();
    return paths_;
}

// ---- the packer and the forward scout's launch ----

ForwardScout Router::newScout() {
    ForwardScout s;
    s.scoutId = nextScoutId_++;
    s.source = self_;
    s.hops = 0;
    s.energy = kEnergyUnset;  // fidelity.md: initial minimum-energy field (infinite)
    rememberScout({self_, s.scoutId}, self_);
    searching_ = true;
    searchStarted_ = now();
    sent(Kind::ForwardScout, true);
    return s;
}

void Router::refreshWindow() {
    // [SUF12] §4.3: M events spread across the paths, M * rho_k on path k,
    // rho_k = DN_k / sum DN (eq. (3)); whole foragers by largest remainder,
    // ties to the older path, in integers so the split is exact (golden rule 5)
    windowStale_ = false;
    std::uint64_t total = 0;
    for (const Path& p : paths_)
        total += usable(p) ? p.dance : 0;
    const std::uint64_t m = std::max<std::uint32_t>(1, config_.foragerWindow);
    if (total == 0) {
        for (Path& p : paths_)
            p.quota = 0;
        return;
    }
    std::uint64_t given = 0;
    std::vector<std::pair<std::uint64_t, std::size_t>> remainders;  // (remainder, index)
    for (std::size_t i = 0; i < paths_.size(); ++i) {
        const std::uint64_t share = m * (usable(paths_[i]) ? paths_[i].dance : 0);
        paths_[i].quota = static_cast<std::uint32_t>(share / total);
        given += paths_[i].quota;
        remainders.emplace_back(share % total, i);
    }
    std::stable_sort(remainders.begin(), remainders.end(),
                     [](const auto& a, const auto& b) { return a.first > b.first; });
    for (std::size_t k = 0; given < m && k < remainders.size(); ++k, ++given)
        ++paths_[remainders[k].second].quota;
}

Path* Router::choosePath() {
    if (paths_.empty()) return nullptr;
    // [SUF12] §4.5.2: a path with no forager left is invalid until a swarm
    // refills it; ρ (eq. (3)) over the valid paths is unchanged
    if (std::none_of(paths_.begin(), paths_.end(), [&](const Path& p) { return usable(p); }))
        return nullptr;
    std::uint64_t left = 0;
    if (!windowStale_) {
        for (const Path& p : paths_)
            left += p.quota;
    }
    if (left == 0) {
        refreshWindow();  // after M foragers, or when the table changed
        for (const Path& p : paths_)
            left += p.quota;
    }
    if (left == 0) return &paths_.front();  // every dance number is zero
    // the packer picks a forager stochastically within the window's split:
    // a draw over the foragers left, so the window ends exactly M * rho
    double pick = rng_.uniform() * static_cast<double>(left);
    for (Path& p : paths_) {
        pick -= p.quota;
        if (pick < 0 && p.quota > 0) {
            --p.quota;
            return &p;
        }
    }
    for (auto it = paths_.rbegin(); it != paths_.rend(); ++it) {
        if (it->quota > 0) {
            --it->quota;
            return &*it;
        }
    }
    return &paths_.back();
}

EventDecision Router::onEvent() {
    return pack(false);
}

EventDecision Router::pack(bool transit) {
    expire();
    if (Path* p = choosePath()) {
        DataHeader h;
        h.source = self_;
        h.sink = p->sink;
        h.pathId = p->pathId;
        h.hops = 0;
        h.energy = kEnergyUnset;
        if (p->outstanding == 0) p->oldestOutstanding = now();
        ++p->outstanding;
        p->lastActive = now();
        const Decision d = Decision::unicast(p->nextHop, h);
        if (config_.pathRemovalByDance) spend(*p);
        return {d};
    }
    if (config_.pathRemovalByDance && !paths_.empty()) {
        // [SUF12] §4.5.2: every path has spent its foragers; scouting starts
        // only once they are all removed, so the event waits in the cache
        if (queuedEvents_ >= config_.eventCacheSize) return {Decision::drop()};
        ++queuedEvents_;
        armDanceTimer();
        return {Decision{RouteAction::Queue, swarm::core::kInvalidAddress, std::nullopt}};
    }
    if (config_.scoutSuppression && paths_.empty() && !transit) {
        // [SUF12] §4.2.3: a neighbour found a path and beaconed; it is this
        // node's sink for the event, which leaves as a transit forager (§4.3)
        if (const BeaconEntry* b = bestBeacon()) {
            DataHeader h;
            h.source = self_;
            h.sink = b->node;
            h.pathId = kTransitPathId;
            h.hops = 0;
            h.energy = kEnergyUnset;
            if (observer_) observer_->onDataDecision(h.sink, RouteAction::Unicast);
            return {Decision::unicast(h.sink, h)};
        }
        // a neighbour is scouting: no parallel scout; the event waits for its
        // beacon, or for the end of the deferral
        if (deferring_ && now() < deferUntil_ && !searching_) {
            if (queuedEvents_ >= config_.eventCacheSize) return {Decision::drop()};
            ++queuedEvents_;
            armDeferTimer();
            return {Decision{RouteAction::Queue, swarm::core::kInvalidAddress, std::nullopt}};
        }
    }
    if (!searching_ || now() - searchStarted_ > config_.scoutTimeout) {
        // the event rides in the forward scout's payload ([ZSAC13] p. 3)
        return {Decision::broadcast(newScout())};
    }
    if (queuedEvents_ >= config_.eventCacheSize) return {Decision::drop()};
    ++queuedEvents_;
    armRetry();  // a new forward scout after the timeout, if no path comes
    return {Decision{RouteAction::Queue, swarm::core::kInvalidAddress, std::nullopt}};
}

// ---- scouting ----

void Router::rememberScout(const GenKey& key, NodeAddress from) {
    if (scoutCache_.size() >= config_.scoutCacheSize && !scoutOrder_.empty()) {
        scoutCache_.erase(scoutOrder_.front());
        scoutOrder_.pop_front();
    }
    scoutCache_[key] = ScoutEntry{from, now(), false};
    scoutOrder_.push_back(key);
}

std::map<Router::PathKey, Router::Forwarding>::iterator
Router::eraseForwarding(std::map<PathKey, Forwarding>::iterator it) {
    // a sink's foragers waiting on this path go with it (the one swarm timer
    // finds nothing for them when it fires)
    waiting_.erase(it->first);
    return forwarding_.erase(it);
}

void Router::addForwarding(const PathKey& key, const Forwarding& f) {
    if (auto existing = forwarding_.find(key); existing != forwarding_.end()) {
        eraseForwarding(existing);
    }
    if (forwarding_.size() >= config_.forwardingTableSize) {
        // the least recently used entry goes first (golden rule 7)
        auto oldest = std::min_element(
            forwarding_.begin(), forwarding_.end(),
            [](const auto& a, const auto& b) { return a.second.at < b.second.at; });
        eraseForwarding(oldest);
    }
    forwarding_[key] = f;
}

void Router::armRetry() {
    if (retryArmed_) return;
    retryArmed_ = true;
    retryDue_ = searchStarted_ + config_.scoutTimeout;
    timers_.schedule(std::max<Time>(0.0, retryDue_ - now()), [this] { onRetry(); });
}

void Router::onRetry() {
    retryArmed_ = false;
    expire();
    if (queuedEvents_ == 0 || !paths_.empty()) return;  // nothing waits, or a path came
    if (config_.scoutSuppression && deferring_ && deferUntil_ > retryDue_) {
        // a neighbour's scout holds the suppression wait past this retry: the
        // deferral timer scouts when the wait ends with no beacon (deadlines
        // compared, not now(), #92)
        armDeferTimer();
        return;
    }
    // The timer was armed for this search's timeout, so firing means it has
    // come: no comparison with now(), which a scheduler that rounds deadlines
    // may put a fraction of a tick early, re-arming at zero delay forever (#92).
    // A search started since then moves the deadline later.
    if (searchStarted_ + config_.scoutTimeout <= retryDue_) {
        // the waiting events stay in the adapter's queue; the scout carries none
        const ForwardScout s = newScout();
        if (controlSink_) controlSink_(Decision::broadcast(s));
    }
    armRetry();
}

std::vector<Decision> Router::onForwardScout(const ForwardScout& scout, NodeAddress from) {
    received(Kind::ForwardScout);
    expire();
    std::vector<Decision> out;
    const GenKey gen{scout.source, scout.scoutId};
    if (scout.source == self_) return out;  // our own scout, echoed back

    ForwardScout s = scout;
    s.hops = incremented(s.hops);

    if (isSink_) {
        auto [it, fresh] = sinkGenerations_.try_emplace(gen);
        if (fresh) {
            sinkGenerationOrder_.push_back(gen);
            if (sinkGenerationOrder_.size() > config_.scoutCacheSize) {
                sinkGenerations_.erase(sinkGenerationOrder_.front());
                sinkGenerationOrder_.pop_front();
            }
            out.push_back(Decision::deliver());  // the event in the scout's payload
        }
        auto& seen = it->second.neighbours;
        if (seen.size() >= config_.maxPaths ||
            std::find(seen.begin(), seen.end(), from) != seen.end()) {
            return out;
        }
        seen.push_back(from);
        BackwardScout b;
        b.scoutId = s.scoutId;
        b.source = s.source;
        b.sink = self_;
        if (nextPathId_ == kTransitPathId) ++nextPathId_;  // reserved for transit foragers
        b.pathId = nextPathId_++;
        b.hops = s.hops;
        b.energy = kEnergyUnset;  // reset to infinite at the sink
        addForwarding({self_, b.pathId}, Forwarding{self_, from, now()});
        out.push_back(Decision::unicast(from, b));
        sent(Kind::BackwardScout, false);
        return out;
    }

    if (config_.scoutSuppression && s.hops == 1 && from == scout.source) {
        // [SUF12] §4.2.3: a neighbour started scouting; this node does not
        // start its own for the suppression wait
        deferring_ = true;
        deferUntil_ = std::max(deferUntil_, now() + config_.suppressionWait);
    }
    s.energy = minEnergy(s.energy, ownEnergy());
    auto cached = scoutCache_.find(gen);
    if (cached != scoutCache_.end()) {
        // a replica ([SUF12] §4.2.1): killed; if the first copy was
        // rebroadcast and no backward scout has used the entry yet, a copy
        // with a higher reward (eq. (1)) takes over its previous hop
        ScoutEntry& e = cached->second;
        const double r = reward(s.energy, s.hops);
        if (e.rebroadcast && !e.answered && r > e.reward) {
            e.prevHop = from;
            e.reward = r;
            e.hops = s.hops;
        }
        out.push_back(Decision::drop());
        return out;
    }
    rememberScout(gen, from);
    const bool rebroadcast =
        s.hops <= config_.unconditionalHops || rng_.uniform() < config_.rebroadcastProbability;
    ScoutEntry& entry = scoutCache_[gen];
    entry.rebroadcast = rebroadcast;
    entry.reward = reward(s.energy, s.hops);
    entry.firstHops = s.hops;
    entry.hops = s.hops;
    if (rebroadcast) {
        out.push_back(Decision::broadcast(s));
        sent(Kind::ForwardScout, true);
    } else {
        out.push_back(Decision::drop());
    }
    return out;
}

void Router::addPath(const Path& p) {
    std::optional<std::uint32_t> evictedDance;
    while (true) {
        for (const Path& q : paths_) {
            if (q.sink == p.sink && q.pathId == p.pathId) return;
        }
        if (paths_.size() < config_.maxPaths) break;
        auto worst =
            std::min_element(paths_.begin(), paths_.end(),
                             [](const Path& a, const Path& b) { return a.dance < b.dance; });
        if (worst->dance >= p.dance) return;
        // A second round only follows a call back that filled the table again;
        // each must evict a better path than the last, so they end.
        if (evictedDance && worst->dance <= *evictedDance) return;
        evictedDance = worst->dance;
        const Path evicted = *worst;
        paths_.erase(worst);
        windowStale_ = true;
        if (observer_) observer_->onRouteChanged(evicted.sink, evicted.nextHop, false);
    }
    paths_.push_back(p);
    windowStale_ = true;
    if (observer_) observer_->onRouteChanged(p.sink, p.nextHop, true);
}

Decision Router::onBackwardScout(const BackwardScout& scout, NodeAddress from) {
    received(Kind::BackwardScout);
    expire();
    const GenKey gen{scout.source, scout.scoutId};
    const PathKey key{scout.sink, scout.pathId};

    if (scout.source == self_) {
        Path p;
        p.sink = scout.sink;
        p.pathId = scout.pathId;
        p.nextHop = from;
        p.hops = scout.hops;
        p.energy = scout.energy;
        p.dance = danceNumber(p.energy, queuedEvents_, config_);  // [SUF12] eq. (2)
        p.lastActive = now();
        if (config_.pathRemovalByDance) {
            p.foragersLeft = p.dance;
            p.danceZeroAt = now();
        }
        addPath(p);
        if (config_.pathRemovalByDance && p.foragersLeft == 0) armDanceTimer();
        const bool wasSearching = searching_;
        searching_ = false;
        if (queuedEvents_ > 0) {
            queuedEvents_ = 0;
            if (routeReady_) routeReady_();
        }
        if (config_.scoutSuppression && wasSearching) {
            // [SUF12] §4.2.3: the first path of this discovery; the neighbours
            // that held back learn this node is their sink, and its energy
            sent(Kind::Beacon, true);
            return Decision::broadcast(Beacon{self_, ownEnergy()});
        }
        return Decision::none();
    }

    if (auto loop = forwarding_.find(key); loop != forwarding_.end()) {
        // a second visit: a loop; drop it and flush the entry ([IJARCCE13] p. 2963)
        eraseForwarding(loop);
        return Decision::drop();
    }
    auto cached = scoutCache_.find(gen);
    if (cached == scoutCache_.end() || cached->second.answered) {
        // no forward scout passed here, or this node already serves another
        // path of the generation: paths stay node-disjoint
        return Decision::drop();
    }
    cached->second.answered = true;
    const NodeAddress prevHop = cached->second.prevHop;
    addForwarding(key, Forwarding{from, prevHop, now()});
    BackwardScout b = scout;
    b.energy = minEnergy(b.energy, ownEnergy());
    // the sink counted the first copy's hops; a replica that took over this
    // entry's previous hop shortens (or lengthens) the source side by its own
    const int corrected = int{b.hops} - int{cached->second.firstHops} + int{cached->second.hops};
    b.hops = static_cast<std::uint8_t>(std::clamp(corrected, 1, 0xFF));
    sent(Kind::BackwardScout, false);
    return Decision::unicast(prevHop, b);
}

// ---- foraging and swarming ----

Decision Router::onData(DataHeader& header, NodeAddress /*from*/) {
    if (isTransit(header)) {
        // [SUF12] §4.3: a neighbour's event, for which this node is the sink;
        // a sink takes it, a source hands it to its packer (no aggregation)
        if (isSink_) {
            if (observer_) observer_->onDataDecision(self_, RouteAction::Deliver);
            return Decision::deliver();
        }
        return pack(true).decision;
    }
    expire();
    auto it = forwarding_.find({header.sink, header.pathId});
    if (it == forwarding_.end()) {
        if (observer_) observer_->onDataDecision(header.sink, RouteAction::Drop);
        return Decision::drop();
    }
    it->second.at = now();
    header.hops = incremented(header.hops);
    if (it->second.nextHop == self_) {
        // the sink: the forager waits to return in a swarm
        const PathKey key{header.sink, header.pathId};
        auto [w, fresh] = waiting_.try_emplace(key);
        if (fresh) w->second.due = now() + config_.sinkSwarmWait;
        w->second.source = header.source;
        if (w->second.foragers < 0xFFFF) ++w->second.foragers;
        w->second.hops = std::max(w->second.hops, header.hops);
        w->second.energy = minEnergy(w->second.energy, header.energy);
        armSwarmTimer();
        if (observer_) observer_->onDataDecision(header.sink, RouteAction::Deliver);
        return Decision::deliver();
    }
    header.energy = minEnergy(header.energy, ownEnergy());
    const NodeAddress nextHop = it->second.nextHop;  // read before the report, as below
    if (observer_) observer_->onDataDecision(header.sink, RouteAction::Unicast);
    return Decision::unicast(nextHop, header);
}

void Router::sendSwarm(PathKey key) {
    auto w = waiting_.find(key);
    if (w == waiting_.end()) return;
    Swarm s;
    s.source = w->second.source;
    s.sink = key.first;
    s.pathId = key.second;
    s.foragers = w->second.foragers;
    s.hops = w->second.hops;
    s.energy = w->second.energy;
    waiting_.erase(w);
    expire();
    auto f = forwarding_.find(key);
    if (f == forwarding_.end()) return;  // the path expired meanwhile
    f->second.at = now();
    const NodeAddress prevHop = f->second.prevHop;
    sent(Kind::Swarm, false);
    if (controlSink_) controlSink_(Decision::unicast(prevHop, s));
}

void Router::armSwarmTimer() {
    // one timer for every waiting group, set for the earliest departure: what
    // is pending stays bounded whether or not the scheduler can cancel
    if (swarmTimerArmed_ || waiting_.empty()) return;
    Time earliest = waiting_.begin()->second.due;
    for (const auto& [key, w] : waiting_)
        earliest = std::min(earliest, w.due);
    swarmTimerArmed_ = true;
    swarmDue_ = earliest;
    timers_.schedule(std::max<Time>(0.0, earliest - now()), [this] { onSwarmTimer(); });
}

void Router::onSwarmTimer() {
    swarmTimerArmed_ = false;
    // every group due by the deadline the timer was armed for, not by now():
    // the scheduler may round that deadline a fraction of a tick early (#92)
    std::vector<PathKey> due;
    for (const auto& [key, w] : waiting_) {
        if (w.due <= swarmDue_) due.push_back(key);
    }
    for (const PathKey& key : due)
        sendSwarm(key);
    armSwarmTimer();
}

Decision Router::onSwarm(const Swarm& swarm, NodeAddress /*from*/) {
    received(Kind::Swarm);
    expire();
    if (swarm.source == self_) {
        auto p = std::find_if(paths_.begin(), paths_.end(), [&](const Path& q) {
            return q.sink == swarm.sink && q.pathId == swarm.pathId;
        });
        if (p == paths_.end()) return Decision::none();
        p->outstanding -= std::min<std::uint32_t>(p->outstanding, swarm.foragers);
        p->oldestOutstanding = now();
        p->lastActive = now();
        p->hops = swarm.hops;
        p->energy = swarm.energy;
        // [SUF12] §4.3: a returning swarm updates the path's dance number
        p->dance = danceNumber(p->energy, queuedEvents_, config_);
        windowStale_ = true;  // [SUF12] §4.3: a return refreshes the probability table
        bool refilled = false;
        if (config_.pathRemovalByDance) {
            refilled = p->foragersLeft == 0 && p->dance > 0;
            refill(*p);
        }
        // fidelity.md, Parameters: pL; dropped only when a better path exists
        if (energyFromWire(p->energy) < config_.energyFloor) {
            const std::uint32_t dance = p->dance;
            const bool better = std::any_of(paths_.begin(), paths_.end(),
                                            [&](const Path& q) { return q.dance > dance; });
            if (better) {
                const NodeAddress nextHop = p->nextHop;
                paths_.erase(p);
                refilled = false;
                if (observer_) observer_->onRouteChanged(swarm.sink, nextHop, false);
            }
        }
        if (refilled && queuedEvents_ > 0) {
            // the events waiting for a valid path go out on it
            queuedEvents_ = 0;
            if (routeReady_) routeReady_();
        }
        return Decision::none();
    }
    auto it = forwarding_.find({swarm.sink, swarm.pathId});
    if (it == forwarding_.end()) return Decision::drop();
    it->second.at = now();
    const NodeAddress prevHop = it->second.prevHop;
    sent(Kind::Swarm, false);
    return Decision::unicast(prevHop, swarm);
}

// ---- path removal by dance number (Config::pathRemovalByDance) ----

void Router::refill(Path& p) {
    // [SUF12] §4.5.2 read as a forager budget (fidelity.md, Mechanisms: path
    // maintenance): a returning swarm gives the path DN_n (eq. (2)) foragers
    p.foragersLeft = p.dance;
    if (p.foragersLeft == 0) {
        p.danceZeroAt = now();  // FORAGERWAIT from this return
        p.quota = 0;
        armDanceTimer();
    }
}

void Router::spend(Path& p) {
    if (p.foragersLeft == 0) return;
    if (--p.foragersLeft > 0) return;
    p.danceZeroAt = now();
    p.quota = 0;
    windowStale_ = true;  // the window's split leaves the spent path out
    armDanceTimer();
}

void Router::armDanceTimer() {
    // one timer for every spent path, set for the earliest removal: what is
    // pending stays bounded whether or not the scheduler can cancel
    if (danceTimerArmed_) return;
    bool any = false;
    Time earliest = 0;
    for (const Path& p : paths_) {
        if (p.foragersLeft > 0) continue;
        const Time due = p.danceZeroAt + config_.foragerReturnWait;
        if (!any || due < earliest) earliest = due;
        any = true;
    }
    if (!any) return;
    danceTimerArmed_ = true;
    danceDue_ = earliest;
    timers_.schedule(std::max<Time>(0.0, earliest - now()), [this] { onDanceTimer(); });
}

void Router::onDanceTimer() {
    danceTimerArmed_ = false;
    // every spent path due by the deadline the timer was armed for, not by
    // now(): the scheduler may round it a fraction of a tick early (#92)
    const Time deadline = danceDue_;
    removePaths([&](const Path& p) {
        return p.foragersLeft == 0 && p.danceZeroAt + config_.foragerReturnWait <= deadline;
    });
    expire();
    if (paths_.empty() && queuedEvents_ > 0) {
        // [SUF12] §4.5.2: every path to the sink is broken and events wait
        const ForwardScout s = newScout();
        if (controlSink_) controlSink_(Decision::broadcast(s));
        armRetry();
    }
    armDanceTimer();
}

// ---- suppression of parallel scouting (Config::scoutSuppression) ----

Decision Router::onBeacon(const Beacon& beacon, NodeAddress /*from*/) {
    received(Kind::Beacon);
    if (!config_.scoutSuppression || isSink_ || beacon.source == self_) return Decision::none();
    expire();
    // one entry per beaconing neighbour, the newest last; the oldest goes
    // first at the cap (golden rule 7)
    std::erase_if(beacons_, [&](const BeaconEntry& e) { return e.node == beacon.source; });
    if (beacons_.size() >= config_.beaconTableSize) {
        beacons_.erase(beacons_.begin());
    }
    beacons_.push_back(BeaconEntry{beacon.source, beacon.energy, now()});
    if (paths_.empty() && queuedEvents_ > 0) {
        // the events held back for the neighbour's discovery go to it
        queuedEvents_ = 0;
        if (routeReady_) routeReady_();
    }
    return Decision::none();
}

const Router::BeaconEntry* Router::bestBeacon() {
    const Time t = now();
    std::erase_if(beacons_,
                  [&](const BeaconEntry& e) { return t - e.at > config_.beaconLifetime; });
    // [SUF12] §4.2.3: the highest remaining energy; ties to the older entry
    const BeaconEntry* best = nullptr;
    for (const BeaconEntry& e : beacons_) {
        if (!best || energyFromWire(e.energy) > energyFromWire(best->energy)) best = &e;
    }
    return best;
}

void Router::armDeferTimer() {
    if (deferTimerArmed_) return;
    deferTimerArmed_ = true;
    deferDue_ = deferUntil_;
    timers_.schedule(std::max<Time>(0.0, deferUntil_ - now()), [this] { onDeferTimer(); });
}

void Router::onDeferTimer() {
    deferTimerArmed_ = false;
    expire();
    if (queuedEvents_ == 0 || !paths_.empty() || bestBeacon()) return;
    if (deferUntil_ > deferDue_) {
        // a later scout from a neighbour moved the deferral on; compared with
        // the deadline the timer was armed for, not now(), which a scheduler
        // that rounds deadlines may put a tick early (#92)
        armDeferTimer();
        return;
    }
    // no beacon in the suppression wait: this node scouts for its events
    deferring_ = false;
    if (!searching_ || now() - searchStarted_ > config_.scoutTimeout) {
        const ForwardScout s = newScout();
        if (controlSink_) controlSink_(Decision::broadcast(s));
    }
    armRetry();
}

}  // namespace beesensor::core
