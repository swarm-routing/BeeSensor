# BeeSensor: fidelity sheet

What the sources specify, what this implementation does, and where they differ.
Every row cites its source (`[KEY] §x`, `p. N`, `Table N`, `Fig. N`), or says
`repo choice: <reason>`, or `unknown`. Checked by
`swarm-routing/.github` `tools/fidelity/fidelity.py check`.

**Version: v0, being brought to [SUF12].** The sheet began as a v0 from
public secondary sources (maintainer decision of 2026-11-24,
<https://github.com/swarm-routing/.github/issues/881#issuecomment-7147077907>;
org ROADMAP "Public-source v0 protocols"). [SUF12], the version this
repository implements, has since been read in full, and #120 compares every
v0 row with it. This sheet now cites [SUF12] by section, equation, figure,
table and printed page; where `core/` does not yet do what the paper says,
the row says so (`deviation: …`), and `core/` follows in one PR per mechanism
(#120). [SF07] is still unread. Each row says where it comes from:

- `paper`: read in [SUF12].
- `secondary: [KEY]`: an open source with a bibliographic record in
  [`references.bib`](references.bib), at the cited page (v0's rows; none is
  left once [SUF12] settles them).
- `repo choice: …`: [SUF12] names the quantity or leaves the rule open and
  gives no value; the value is this repository's, for the review to accept
  or change.
- `unknown`: not settled by [SUF12], and `core/` does not need a value yet.

Nothing here is from memory, and nothing is taken from BeeAdHoc's sheet
(AGENTS.md rules 10 and 12). The maintainer's own review of this sheet
against [SUF12] gates the anchor and any claim of paper fidelity (golden
rule 10). v0 also drew on two open descriptions without a bibliographic
record; they remain named in a few `repo choice` reasons, where [SUF12]
gives no value and v0's is kept:

- **IJARCCE13** Sridhar, Siddappa & Bhanu Prakash, *Power Aware Routing Protocol
  for MANET's using Swarm Intelligence*, IJARCCE 2(8), 2013, pp. 2960–2965,
  <https://www.ijarcce.com/upload/2013/august/6-o-Sridhar%20H.S-power%20aware%20routing.pdf>.
- **SJET20** Singh, Garg & Parvez, *Challenges on ACO Based and BCO Based
  Routing Protocols in MANETS*, Sch J Eng Tech 8(11), 2020, pp. 222–230,
  <https://saspublishers.com/article/13565/download/>.

These two are labels in this prose only, not bibliography keys: the tooling
(`fidelity.py bib entry`) finds no record for either, and an entry is never
typed by hand.

**Implementation:** `core/` v0 (#40). Each row names what `core/` does; the
constants are in `core/beesensor-config.h`, each citing its Parameters row.

## Sources

<!-- fidelity:sources:begin -->
| Key | Citation | Link |
|---|---|---|
| RF15 | Marjan Kuchaki RAFSANJANI, *A Survey on Algorithms Based on Bee Swarms for Ad Hoc Networks*, Technical report, Walailak University, 2015 | <https://doi.org/10.14456/wjst.2015.2> |
| SF07 | Saleem & Farooq, *BeeSensor: A Bee-Inspired Power Aware Routing Protocol for Wireless Sensor Networks*, Applications of Evolutinary Computing, pp. 81–90 | <https://doi.org/10.1007/978-3-540-71805-5_9> |
| SUF12 | Saleem, Ullah & Farooq, *BeeSensor: An energy-efficient and scalable routing protocol for wireless sensor networks*, Information Sciences 200, 2012, pp. 38–56 | <https://doi.org/10.1016/j.ins.2012.02.024> |
| W05 | Wedde et al., *BeeAdHoc: an energy efficient routing algorithm for mobile ad hoc networks inspired by bee behavior*, Proceedings of the 7th annual conference on Genetic and evolutionary computation, 2005, pp. 153–160 | <https://doi.org/10.1145/1068009.1068034> |
| ZSAC13 | Zungeru et al., *Energy Efficiency Performance Improvements for Ant-Based Routing Algorithm in Wireless Sensor Networks*, Journal of Sensors 2013, 2013, pp. 1–17 | <https://doi.org/10.1155/2013/759654> |
<!-- fidelity:sources:end -->

The entries live in [`references.bib`](references.bib); the table is
generated from it (`fidelity.py bib sources`). [SUF12] is the primary
source. [RF15] and [ZSAC13] were v0's open secondary sources; [ZSAC13] also
ran BeeSensor as a comparator (see *Anchor candidate*). [SF07] is the earlier
paper, unread, for the deviations below. [W05] is BeeAdHoc, cited for the
lineage only.

## Which version of BeeSensor

[SUF12] is primary (#25). It has four agents: packers, which are static, and
scouts, foragers and swarms, which are mobile and share one header and
payload structure ([SUF12] §4.1, p. 42; §3.1). v0 followed the four, as
[RF15] p. 24 does; [ZSAC13] p. 3 lists three. What [SUF12] changes relative
to [SF07] is under *Differences between [SF07] and [SUF12]*.

## Relation to BeeAdHoc

Foragers are the main workers, as in BeeAdHoc ([SUF12] §4.1, p. 42; its
ref. [7]; [W05], swarm-routing/BeeAdHoc), and, like BeeAdHoc, BeeSensor uses
no HELLO or route-error messages ([SUF12] §4.5.2, p. 45). What it changes:

- forward scouts build no source-routing header, so their size does not
  depend on the path length ([SUF12] §4.1, p. 42);
- paths go from an event's source to a sink (many-to-one), evaluated as
  converge-cast and target tracking ([SUF12] §4.2, p. 42; §7, p. 48);
- paths are node-disjoint: a node takes the first backward scout of a
  generation only, so it is on one route of a <source, sink> pair
  ([SUF12] §4.2.2, p. 43; §6, p. 47).

No BeeAdHoc code or value is reused without a row here citing a BeeSensor
source (rule 12).

## Mechanisms

| Mechanism | Source | Implementation | Status |
|---|---|---|---|
| Four agent types: packers (static), scouts, foragers and swarms (mobile, one header and payload structure) | [SUF12] §4.1, p. 42 | `core/` v0 (`beesensor-router.cc`) | paper |
| Packers take each event from the upper layer and hand it to a forager (a route); finding none means no route to a sink | [SUF12] §4.1, p. 42 | `core/` v0 (`beesensor-router.cc`: `onEvent`) | paper |
| Route discovery is reactive: a packer that finds no forager launches a forward scout carrying the event in its payload and broadcasts it | [SUF12] §4.2.1, p. 42 | `core/` v0 (`beesensor-router.cc`: `onEvent`, `newScout`) | paper |
| Scouts are forward scouts (searching for a sink) and backward scouts (building the path back and reporting its quality) | [SUF12] §4.1, §4.2, p. 42 | `core/` v0 (`beesensor-router.cc`) | paper |
| Forward-scout header: agent type, scout ID, source ID, minimum remaining energy (initially ∞), hop count (initially 0); no source-routing header | [SUF12] §4.1, §4.2.1, p. 42 | `core/` v0 (`beesensor-wire.h`: `ForwardScout`) | paper |
| Forward-scout rebroadcast: on the first copy a node increments the hop count; within Hl hops of the source it rebroadcasts unconditionally, beyond with probability pb; it lowers the energy field to its own level if lower | [SUF12] §4.2.1, p. 42 | `core/` v0 (`beesensor-router.cc`: `onForwardScout`); Hl and pb are the Parameters rows HL and Pi | paper |
| Scout cache: an entry holds source ID, scout ID, previous hop, the rebroadcast flag and the reward R of eq. (1); it is removed when no backward scout comes in time | [SUF12] §4.2.1, eq. 1, Fig. 1, pp. 42–43 | `core/` (`ScoutEntry`): (source, scout ID) → previous hop, time, rebroadcast flag, reward R and an answered mark; entries expire after the forwarding-entry lifetime | paper |
| Replicas of a forward scout: a later copy of the same (source, scout ID) is killed at once if the first copy was dropped; if the first was rebroadcast, the copy's reward (eq. (1)) replaces the entry's previous hop and reward when higher, then the copy is killed | [SUF12] §4.2.1, p. 43 | `core/` (`onForwardScout`): the copy's hop count and energy are updated as for a first copy before R is compared; once a backward scout has used the entry, replicas change nothing. The backward scout's hop count, which the sink took from the first copy, is corrected at each node whose previous hop a replica replaced (this repository's: [SUF12] does not say how the source learns the length of a route a replica changed) | paper; the answered guard is this repository's ([SUF12] flushes the entry at that point, which has the same effect) |
| Reward of a scout copy at an intermediate node: R = E/H, the least remaining energy on the path from the node back to the source over its hops; it ranks replicas and steers backward scouts towards the source | [SUF12] §4.2.1, eq. 1, p. 42; [SUF12] §4.5.1, p. 45 | `core/` (`reward()`): kept in each scout-cache entry and compared between replicas; the source does not use it (path choice is by DN_n) | paper |
| The sink extracts the event and passes it up, adds a forwarding entry (a unique path ID, next hop = the sink, previous hop = the node the scout came from), empties the payload, sets the energy field to ∞, writes the path ID and sends the scout, now a backward scout, to that previous hop | [SUF12] §4.2.2, Fig. 1, p. 43 | `core/` v0 (`beesensor-router.cc`: `onForwardScout`); the sink answers each copy that reaches it from a different neighbour, up to the paths kept per sink, so one generation can open several node-disjoint paths ([SUF12] §4.2 has backward scouts establish multiple paths) | paper; the per-neighbour answer and its cap are v0's reading (Parameters: paths kept) |
| Backward scouting: a node takes the matching scout-cache entry, adds a forwarding entry (next hop = the sender, the scout's path ID, previous hop = the cached one), flushes the cache entry so no later backward scout of the generation is taken (a node is on one route only), lowers the energy field to its own level if lower, and forwards to the previous hop | [SUF12] §4.2.2, p. 43 | `core/` v0 (`beesensor-router.cc`: `onBackwardScout`); the entry is marked answered instead of flushed, which refuses a later backward scout of the generation the same way | paper |
| Tables: the source keeps a routing table (source, destination, path ID, next hop, dance number DN_n) and a probability-distribution table of l next-hop neighbours × d sinks; sink and intermediate nodes keep forwarding tables (path ID, next hop, previous hop) | [SUF12] §4.2.2, Fig. 1, pp. 43–44 | `core/`: the source's `Path` holds sink, path ID, next hop, hops, least energy and DN_n; ρ_nd is computed from the paths' DN_n when a forager is sent rather than kept as a separate table; forwarding tables as the paper | paper; the probability table is computed, not stored (same values) |
| Path choice at the source: a returning backward scout gives its path a dance number DN_n (eq. (2)) from the path's least remaining energy, the initial energy E_max, a function α(e) of the events waiting in the cache and the constants β, γ, tied to the neighbour n it came from; neighbour n is chosen for sink d with probability ρ_nd = DN_n / Σ DN_j over the l valid next-hop neighbours (eq. (3)) | [SUF12] §4.2.2, eq. 2, eq. 3, pp. 43–44 | `core/` (`danceNumber`, `choosePath`): DN_n set when the backward scout reaches the source and recomputed by every returning swarm, with α(e) counting the events waiting at that moment; ρ = DN_n / Σ DN_j over the source's paths sets the forager window's split (next row) (with node-disjoint paths, one per next-hop neighbour within a generation); a path with a higher DN_n evicts the lowest when the paths kept per sink are full | paper |
| Forager allocation over a window: M events are spread across the paths in proportion to ρ_nd (M·ρ per path), and the probability table is refreshed after every M foragers and when a forager or swarm returns and updates its dance number | [SUF12] §4.3, pp. 44–45 | `core/` (`refreshWindow`, `choosePath`): a window gives path k M·ρ_k foragers, whole numbers by largest remainder (ties to the older path), and each forager is drawn over the foragers left in the window, so the packer still picks stochastically and the window ends at the exact split; a new window starts after M foragers, when a swarm returns, and when a path comes or goes | paper; refreshed on a swarm's return only, since every return is a swarm (Mechanisms: swarms) |
| Events generated during route discovery wait in a small event cache at the source | [SUF12] §4.3, p. 44 | `core/` v0 (`beesensor-router.cc`: `onEvent`; the events wait in the adapter's queue, counted by the core) | paper |
| Foragers carry events point-to-point along a path, indexed by path ID in the forwarding tables, grouped by path; intermediate nodes make no routing decision | [SUF12] §4.1, p. 42; [SUF12] §4.3, p. 44 | `core/` v0 (`beesensor-router.cc`: `onData`) | paper |
| Suppression of parallel scouting: while a node scouts, its neighbours do not; they cache their events; when a backward scout returns, the scouting node broadcasts a beacon with its remaining energy, and its neighbours send their events to it as their sink, choosing the beacon with the highest energy | [SUF12] §4.2.3, p. 44; [SUF12] §8.2.3, p. 53 | `core/` with `Config::scoutSuppression` (ns-3 attribute `ScoutSuppression`, default off, #126): a non-sink node that hears a forward scout straight from its source (hop count 1 after the increment, sent by the source itself) defers its own scouting for the suppression wait, and an event it has no path for waits in its event cache; a source whose backward scout brings the first path of its discovery broadcasts a `Beacon` (its address and residual energy from `IEnergy`); a node with no path of its own keeps the beacons it hears (bounded, each for the beacon lifetime) and sends its events to the one with the most remaining energy (ties to the older entry), releasing the events it held. If no beacon comes within the wait, the node scouts for its held events. Off, every source with no path scouts on its own, as v0 | paper: [SUF12] §4.2.3, p. 44: "When source node s has initiated a forward scouting, its neighbors do not initiate the process. Rather, they rely on node s to carry their events to a sink node. Like the source node, events detected by the neighbors during the route discovery are stored in an event cache. Once a backward scout returns to node s, it updates the routing table at s and node s now broadcasts a special beacon … The beacon also contains the current energy level of the source. … If a neighboring node receives beacons from multiple sources, it selects the one with highest remaining energy level." repo choice: a neighbour is a node that heard the scout one hop from its source; it defers only while it has no path; beacons are used only by a node with no path of its own; the wait, the beacon lifetime and the beacon table cap (Parameters); a node scouts when the wait ends with no beacon, since [SUF12] does not say what a neighbour does if the source never finds a path. Default off for the A/B of #126 |
| Transit foragers: a source that acts as sink for its neighbours extracts their events and passes them up; its application may aggregate them before a packer sends them on | [SUF12] §4.3, p. 44 | `core/` with `Config::scoutSuppression`: a transit forager is a `DataHeader` whose path ID is `kTransitPathId` (0, never a sink's path ID), sent to the beaconing neighbour; that node hands the event to its packer (`onData` returns the packer's decision: a forager on its own path, a forward scout carrying it, or the event cache), and the ns-3 adapter carries the decision out as for its own event; a sink that receives one delivers it. No aggregation. A transit event never leaves on another beacon, also when its node held it in the event cache and offers it again (`onTransitEvent`; the adapter marks it with its own deferred-queue hold class), so transit foragers make one hop | paper: [SUF12] §4.3, p. 44: "A source node also acts as a sink for the neighboring sources. Therefore, it might receive foragers from its 1-hop neighbors, which we call transit foragers. On reception of transit foragers, a source node extracts the event and passes it to the application. The application might aggregate multiple events into a single event, in which case it then passes them down to a packer for transportation to the sink node." repo choice: no aggregation (the benchmark's events are independent; aggregation is the application's, not the routing protocol's); one transit hop, so a transit event cannot loop between beaconing neighbours |
| Swarms: foragers return to the source piggy-backed on link-layer acknowledgements, or explicitly in a swarm; a swarm carries every forager of one path ID and travels back on the forwarding tables' previous hops after the foragers waited at the sink | [SUF12] §4.1, p. 42; [SUF12] §4.4, p. 45 | `core/` v0: the sink holds a path's foragers for the sink wait, then sends one `Swarm` to the previous hop; no link-layer piggy-back (the adapter has no hook for it), so every return is a swarm | paper; deviation: no piggy-back |
| A swarm does not advertise a path whose least remaining energy is below the threshold E_th while better paths exist, so poor paths leave the routing table | [SUF12] §4.4, p. 45 | `core/` (`beesensor-router.cc`: `onSwarm`): a better path is one with a higher DN_n; E_th is the Parameters row pL | paper |
| Loop freedom: the reward of eq. (1) steers backward scouts towards the source, and a backward scout that reaches a node a second time is dropped and the node's entry flushed | [SUF12] §4.5.1, p. 45 | `core/` drops and flushes a second visit (`onBackwardScout`); backward scouts follow the previous hop of the higher-reward replica (Mechanisms: replicas) | paper |
| Path maintenance without HELLO or RERR: a path is valid while it has foragers; when its dance number reaches zero it is removed after FORAGERWAIT; forward scouting starts only when every path to the sink is broken and events wait; foragers have a TTL and forwarding entries a lifetime | [SUF12] §4.5.2, p. 45 | `core/` v0: each forager sent counts as outstanding until a swarm returns it. A path with foragers out and no swarm back for FORG is removed; FORG counts from the first send while none was out, then from each swarm's arrival, so a path that keeps returning foragers survives one lost on a lossy link. A path idle (no forager sent or returned) for the forager TTL is removed too. Forwarding entries expire after their lifetime unless a forager or swarm refreshes them, taking the sink's waiting foragers with them; one sink-wide timer sends each waiting group's swarm when it is due, so what is pending stays bounded. A new forward scout leaves only when no path is left: on the next event once the last scout went unanswered for the scout timeout, or from a timer while events wait. With `Config::pathRemovalByDance` (ns-3 attribute `PathRemovalByDance`, default off, #126) the trigger is the paper's, read as a forager budget: a path has DN_n foragers (eq. (2), at the backward scout and at each swarm's return), each forager sent spends one; at zero the path is not chosen (ρ of eq. (3) over the other paths is unchanged), events wait in the cache, no forward scout leaves while it exists, and it is removed FORAGERWAIT after reaching zero unless a swarm refills it; once every path is removed and events wait, a forward scout leaves. v0's unreturned-forager rule is off with the switch; the idle expiry stays | paper: [SUF12] §4.5.2, p. 45: "A path at a source node remains valid if it has foragers for it. The moment the dance number of a path in the routing table becomes zero, the path becomes invalid and the corresponding entry in the routing table is removed after a specific time period i.e. FORAGERWAIT. Remember, we must wait for the foragers that might be on their return journey towards the source node", and "forward scouting is initiated only if: (1) all the paths to a sink node are broken, and (2) events are still being generated or are waiting in cache". repo choice: one forager sent spends one unit of DN_n, a returning swarm refills the budget with eq. (2), and FORAGERWAIT counts from the moment the budget reaches zero (or from a return that recomputes DN_n as zero); [SUF12] does not state these mechanics, and eq. (2) read alone cannot trigger removal: with β = 1 it reaches zero only at zero residual energy, and a broken path never gets the swarm that would recompute it (orchestrator decision under swarm-routing/.github#1197, recorded on #126). Deviation while the switch is off (the default): the removal trigger is v0's unreturned foragers; the A/B of #126 decides the default |
| Hierarchical design: long-haul nodes and an access point above the sensors; ring search (the forward scout's TTL raised per generation until a long-haul node answers, then kept); the nearest long-haul node chosen, ties at random | [SUF12] §6, Fig. 2, pp. 47–48 | not in `core/` v0: a flat network with one sink | paper; not implemented: the benchmark family is flat converge-cast (golden rule 13); a later default-off mechanism if adopted |
| Formal models of routing overhead and route-discovery probability, which motivate Hl and pb | [SUF12] §5, eq. 4, eq. 12, pp. 45–47 | not in `core/`: analysis, not a mechanism | paper; not implemented: no rule to carry out |
| Control packets and their fields as a versioned wire header (golden rule 3) | repo choice: [SUF12] §4.2.1 and §4.2.2 give the fields but no layout, field widths or energy unit; the layout is this repository's (one version byte, little-endian) | `core/` (`beesensor-wire.h`): kind byte after the version; energy in 1/10000 of a full battery, 0xFFFF the infinite start value; roundtrip, fail-closed and seeded fuzz tests. Version 2 (#126) adds the `Beacon` (kind 5: source, energy; 8 bytes) and reserves path ID 0 for transit foragers; version 1 messages are refused | repo choice |

## Parameters

| Parameter | Value | Source | Notes |
|---|---|---|---|
| HL, the paper's Hl: the hop radius of unconditional forward-scout rebroadcast | 2 | repo choice: [SUF12] §4.2.1 names Hl and proposes it as a function of the estimated source–sink hops, but gives no value; v0's 2 follows IJARCCE13 p. 2964 | repo choice; a hop-estimate Hl is not in v0 |
| Pi, the paper's pb: rebroadcast probability beyond Hl | 0.5 | repo choice: [SUF12] §4.2.1 names pb and §8.2.3 says it was raised relative to [SF07], but neither gives a value | repo choice; to be measured by A/B |
| Initial minimum-energy field of a forward scout, and its reset at the sink | ∞ (residual fraction > 1) | [SUF12] §4.2.1, p. 42; [SUF12] §4.2.2, p. 43 | energy is swarm-core `IEnergy`'s residual fraction in [0, 1], NaN when unknown (golden rule 11); ∞ is the wire value 0xFFFF |
| Reward of a scout copy, R_is | E_is / H_is | [SUF12] §4.2.1, eq. 1, p. 42 | E_is: least remaining energy on the path from node i to source s; H_is: its hops. [SUF12] reports comparing it with R = E in simulation. `reward()` computes it (an unknown reading acts as a full battery; at least one hop); kept per scout-cache entry; see the Mechanisms reward row |
| Dance number of the path through neighbour n, DN_n | ⌈ \|β − (E_max − E^r_pid)\| / γ × α(e) ⌉ | [SUF12] §4.2.2, eq. 2, p. 43 | E^r_pid: the path's least remaining energy, from the backward scout or the last swarm. [SUF12] says DN_n falls as E_max − E^r_pid grows and rises with α(e); the absolute value makes it fall only while E_max − E^r_pid ≤ β (with β = γ = α(e) = 1, deficits 1 and 2 give 0 and 1), so the stated behaviour over every energy level needs β ≥ E_max, as `core/`'s β = E_max = 1 is. `core/` (`danceNumber`) rounds up with a 1e-9 slack (so 0.9/0.1 gives 9, not 10) and caps DN at 65535 (golden rule 7) |
| Path choice probability, ρ_nd | DN_n / Σ_{j=1..l} DN_j | [SUF12] §4.2.2, eq. 3, p. 44 | over the l valid next-hop neighbours for sink d; `core/` takes the sum over the source's paths (`choosePath`) |
| beta, gamma: β and γ, the dance-number constants | 1; 0.1 | repo choice: [SUF12] §4.2.2 calls them user-defined constants and gives no values; β = E_max makes \|β − (E_max − E)\| equal E, so DN_n is proportional to the path's least remaining energy and falls as the paper says; γ = 0.1 gives a full path DN 10 with nothing waiting | repo choice; `Config::danceBeta`, `Config::danceGamma` |
| alpha(e), α(e): the events-waiting factor of the dance number | 1 + e | repo choice: [SUF12] §4.2.2 makes it a function of the number e of events waiting in the cache, larger when more wait, and gives no form; 1 + e is the simplest increasing one that is not zero when none waits | repo choice; e is the source's count of waiting events when DN_n is computed |
| E_max, the initial (maximum) energy in eq. (2) | 1 (a full battery) | repo choice: [SUF12] §4.2.2 uses absolute levels in joules; `core/` reads energy only as `IEnergy`'s residual fraction (golden rule 11), in which the initial level is 1 | repo choice; a constant in `danceNumber` |
| M, the forager window | 10 events | repo choice: [SUF12] §4.3 gives no value; 10 lets a path with ρ ≥ 0.1 take a forager in every window, and keeps the table's refresh frequent | repo choice; `Config::foragerWindow`; at least 1 |
| pL, the paper's E_th: energy floor below which a swarm does not advertise a path | 0.1 | repo choice: [SUF12] §4.4 names E_th, no value | repo choice; a residual fraction |
| FORG, the paper's FORAGERWAIT: wait before removing a path | 1 s | repo choice: [SUF12] §4.5.2 names FORAGERWAIT, no value | repo choice; v0 starts it from unreturned foragers, `Config::pathRemovalByDance` from a dance number spent to zero (Mechanisms: path maintenance) |
| Forager wait at the sink before a swarm leaves | 0.5 s | repo choice: [SUF12] §4.1 has foragers wait at the sink for a time it does not give | repo choice |
| Forager TTL; forwarding-entry lifetime | 10 s; 30 s | repo choice: [SUF12] §4.5.2 names both, no values | repo choice; v0's scout-cache entries share the forwarding-entry lifetime ([SUF12] §4.2.1 gives no value for theirs) |
| Event cache size at the source; paths kept per sink | 64 events; 4 paths | repo choice: [SUF12] §4.3 calls the cache small and gives no size, and gives no path count (golden rule 7: bounded) | repo choice; a sink also opens at most this many paths per scout generation |
| Scout timeout, after which a new forward scout may replace an unanswered one | 1 s | repo choice: [SUF12] gives no re-scouting wait | repo choice |
| Table caps: scout cache, forwarding table, beacon table | 256; 256; 8 | repo choice: [SUF12] gives no table sizes (golden rule 7: bounded); 8 beacons covers a sensor's one-hop neighbours at the benchmark's densities | repo choice; oldest evicted first; the beacon table with `Config::scoutSuppression` only |
| Suppression wait: how long a node defers its own scouting after hearing a neighbour's forward scout | 1 s | repo choice: [SUF12] §4.2.3 has neighbours wait for the source's beacon and gives no wait; the scout timeout (1 s), after which the source itself would scout again | repo choice; `Config::suppressionWait`; with `Config::scoutSuppression` only |
| Beacon lifetime: how long a heard beacon stays usable | 10 s | repo choice: [SUF12] §4.2.3 gives none; the forager TTL (10 s), the time a source's unused path lives | repo choice; `Config::beaconLifetime`; with `Config::scoutSuppression` only |
| Forward-scout broadcast jitter (ns-3 adapter) | uniform in [0, 10 ms] | repo choice: [SUF12] gives none (its Prowler MAC is not ns-3's); 802.11 broadcasts have no acknowledgement, so two relays hidden from each other that rebroadcast the same scout at once collide at every node between them, and a source behind them never reaches the sink | repo choice; `ns3::beesensor::RoutingProtocol` attribute `BroadcastJitter`, drawn from the seeded `Rng()` (org rule 5); not in `core/` |

## Anchor candidate

| Trend | Scenario | Metric | Comparators | Source |
|---|---|---|---|---|
| In static converge-cast, BeeSensor has the least control overhead of the four protocols at every size; its packet-delivery ratio is below FP-Ant's at every size, above EEABR's at every size, and above AODV's at 49 nodes and from 100 nodes up (below it at 64 and 81); its lifetime is at or above AODV's up to 121 nodes and one point below at 144 | Prowler; 49, 64, 81, 100, 121, 144 nodes placed at random at the density of 49 nodes in 140 m × 140 m; 35 m range; symmetric links; multiple sources, one sink; 512-bit events at 1/s; 20 J initial energy; 300 s; 10 runs | packet-delivery ratio, control overhead (control bits per Kbit delivered), lifetime (mean minus standard deviation of remaining energy, %) | FP-Ant, EEABR, AODV | [SUF12] §7, p. 48; [SUF12] §8.1, Table 1, Table 2, pp. 49–51 |
| In a static converge-cast scenario, BeeSensor delivers 90.9 % of events at 18.97 J total energy against EEABR's 92.4 % at 16.66 J and SC's 68.7 % at 14.95 J (a third-party re-implementation) | RMASE, random topologies of 9–100 nodes, 512-bit events at 4/s per source, 100 s, 10 runs | success rate, energy consumption, energy efficiency | EEABR, SC (ant-based), IEEABR | [ZSAC13] Table 1, Table 2 |

**Not chosen yet; the anchor gate stays open.** The first row is [SUF12]'s
own evaluation, the anchor candidate (#120). It is the maintainer's to
accept, after the maintainer's own review of this sheet against [SUF12]
(golden rule 10); only then is it pre-registered. [SUF12] compares no other
bee algorithm, so v0's candidate from [RF15] Table 2 (the least energy among the
bee algorithms surveyed) is withdrawn: [SUF12] does not make that claim.
The second row is a re-implementation by others, kept for reference.
Until an anchor is reproduced, no number from this implementation is a
benchmark result (swarm-routing/.github#881); v0.1.0, released on the
maintainer's word before the gates (#113), changes none of this.

## Differences between [SF07] and [SUF12]

[SF07] is unread; what [SUF12] says it changed relative to [SF07] (its
ref. [26]):

- pb, the rebroadcast probability beyond Hl, was raised, on the insight of
  the route-optimality model (eq. (12)) ([SUF12] §8.2.3, p. 53);
- suppression of parallel scouting was added to pay for the extra control
  overhead of the higher pb ([SUF12] §8.2.3, p. 53; §4.2.3, p. 44);
- the hierarchical design with long-haul nodes and ring search is new in
  [SUF12] §6, pp. 47–48, motivated by its §5 models.

Anything else that differs waits on reading [SF07] (#25).
