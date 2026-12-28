# Configuration

Every parameter of BeeSensor: its default, its unit, where the default comes
from and how to change it. For someone reproducing a result or tuning a
scenario.

[Saleem, Ullah and Farooq, 2012](https://doi.org/10.1016/j.ins.2012.02.024)
names most of these quantities but gives no values, so almost every default
is this repository's choice, and none has been tuned by a benchmark yet. The
section after a source says where the paper names the quantity; the full
reasoning is in [fidelity.md, Parameters](fidelity.md#parameters).

## How to set a parameter

An ns-3 attribute, on the command line of any program that parses it with
`ns3::CommandLine`, or in code before the protocol is installed:

```bash
# from the repository's folder, with swarm-adapter-ns3 beside it (development.md, "Get the code")
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "beesensor-example --seed=1 --ns3::beesensor::RoutingProtocol::ScoutSuppression=true" \
    swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
```

```cpp
Config::SetDefault("ns3::beesensor::RoutingProtocol::ScoutSuppression", BooleanValue(true));
```

The other constants have no attribute. In ns-3 they change only by editing
`core/beesensor-config.h` and rebuilding ("rebuild" below). A program that
uses `core/` directly sets any field of `beesensor::core::Config` and passes
it to the `Router`.

## The ns-3 module

Attributes of `ns3::beesensor::RoutingProtocol`, declared in
[`ns3/model/beesensor-routing-protocol.cc`](../ns3/model/beesensor-routing-protocol.cc).
All but `BroadcastJitter` are read when the node starts.

| Name | Type | Default | Unit | Range | Source | Set by |
|---|---|---|---|---|---|---|
| `Sink` | `bool` | `false` | none | `true`, `false` | implementation choice: a node is a sink only when the scenario says so | `BeeSensorHelper::SetSinks`, or the attribute `Sink` |
| `BroadcastJitter` | `Time` | `10ms` | ms | 0 or more | implementation choice: two relays that cannot hear each other would otherwise repeat a scout at once and collide | attribute `BroadcastJitter` |
| `PathRemovalByDance` | `bool` | `false` | none | `true`, `false` | 2012 §4.5.2; off until an A/B run shows its effect | attribute `PathRemovalByDance` |
| `ScoutSuppression` | `bool` | `false` | none | `true`, `false` | 2012 §4.2.3, §4.3; off until an A/B run shows its effect | attribute `ScoutSuppression` |

Two more limits come from swarm-adapter-ns3's `ns3::DeferredPacketQueue`,
which holds the waiting events: its attributes `MaxPackets` and `MaxAge`
apply next to `eventCacheSize` below.

## The core

Fields of `beesensor::core::Config`, declared in
[`core/beesensor-config.h`](../core/beesensor-config.h).

### Finding a path

| Name | Type | Default | Unit | Range | Source | Set by |
|---|---|---|---|---|---|---|
| `unconditionalHops` | `uint8_t` | `2` | hops | 0 to 255 | implementation choice: §4.2.1 names it (Hl), an open description of BeeSensor gives 2 | rebuild |
| `rebroadcastProbability` | `double` | `0.5` | none | 0 to 1 | implementation choice: §4.2.1 names it (pb); to be measured | rebuild |
| `scoutTimeout` | `double` | `1.0` | s | above 0, in ns-3 at least 1 ns; at 0 a waiting event restarts the search endlessly at the same instant | implementation choice: the paper gives no wait before a new search | rebuild |
| `eventCacheSize` | `size_t` | `64` | events | 0 or more; 0 holds none | implementation choice: §4.3 calls the cache small | rebuild |

### Choosing a path

| Name | Type | Default | Unit | Range | Source | Set by |
|---|---|---|---|---|---|---|
| `danceBeta` | `double` | `1.0` | none | any; below 1, a weaker path can score higher | implementation choice: 1, a full battery, makes a path's score proportional to its least remaining energy for a given number of waiting events, before it is rounded up and capped at 65535 (§4.2.2, eq. 2, β) | rebuild |
| `danceGamma` | `double` | `0.1` | none | above 0; otherwise every path scores 0 | implementation choice: a full path scores 10 with nothing waiting (§4.2.2, eq. 2, γ) | rebuild |
| `foragerWindow` | `uint32_t` | `10` | events | 1 or more; 0 counts as 1 | implementation choice: a path with a tenth of the total score still gets one event in every window (§4.3, M) | rebuild |
| `maxPaths` | `size_t` | `4` | paths | 1 or more; 0 counts as 1 | implementation choice: the paper gives no number | rebuild |
| `energyFloor` | `double` | `0.1` | none (fraction of a full battery) | 0 to 1 | implementation choice: §4.4 names it (E_th) | rebuild |

### Keeping and dropping a path

| Name | Type | Default | Unit | Range | Source | Set by |
|---|---|---|---|---|---|---|
| `foragerReturnWait` | `double` | `1.0` | s | above `sinkSwarmWait` plus the way there and back, or live paths are dropped | implementation choice: §4.5.2 names it (FORAGERWAIT) | rebuild |
| `sinkSwarmWait` | `double` | `0.5` | s | 0 or more | implementation choice: §4.1 has foragers wait at the sink, for a time it does not give | rebuild |
| `foragerTtl` | `double` | `10.0` | s | 0 or more | implementation choice: §4.5.2 names it | rebuild |
| `forwardingLifetime` | `double` | `30.0` | s | 0 or more | implementation choice: §4.5.2 names it; also the lifetime of the scout cache | rebuild |
| `scoutCacheSize` | `size_t` | `256` | entries | 1 or more; 0 counts as 1 | implementation choice: a cap, so memory stays bounded | rebuild |
| `forwardingTableSize` | `size_t` | `256` | entries | 1 or more; 0 counts as 1 | implementation choice: a cap, so memory stays bounded | rebuild |
| `pathRemovalByDance` | `bool` | `false` | none | `true`, `false` | §4.5.2; off until an A/B run shows its effect | attribute `PathRemovalByDance` |

### Holding back parallel searches

Used with `scoutSuppression` only.

| Name | Type | Default | Unit | Range | Source | Set by |
|---|---|---|---|---|---|---|
| `scoutSuppression` | `bool` | `false` | none | `true`, `false` | §4.2.3, §4.3; off until an A/B run shows its effect | attribute `ScoutSuppression` |
| `suppressionWait` | `double` | `1.0` | s | 0 or more | implementation choice: as long as `scoutTimeout`, after which the neighbour would search again itself | rebuild |
| `beaconLifetime` | `double` | `10.0` | s | 0 or more | implementation choice: as long as `foragerTtl`, how long a source's unused path lives | rebuild |
| `beaconTableSize` | `size_t` | `8` | entries | 1 or more; 0 counts as 1 | implementation choice: enough for a sensor's direct neighbours in the benchmark scenarios | rebuild |

## Changing a default

A new value needs its source, a paired benchmark run that shows its effect
(golden rule 6), and its row in [fidelity.md](fidelity.md#parameters) and
here in the same pull request.
