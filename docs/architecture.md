# Architecture

How BeeSensor is built: its layers, the ports between them, and which class
does what. For someone about to read or change the code. Where it sits in
the org: [the org's architecture](https://github.com/swarm-routing/.github/blob/main/docs/architecture.md).

## Layers

```mermaid
flowchart TB
    ns3["ns-3: IPv4, Wi-Fi, energy sources, the event queue"]
    adapter["ns3/ adapter<br/>RoutingProtocol on SwarmRoutingBase"]
    core["core/<br/>Router, the wire messages, Config"]
    shared["swarm-core core/<br/>RouteDecision, ports, wire helpers"]

    ns3 -->|"packets"| adapter
    adapter -->|"onEvent, onData, onForwardScout, onBackwardScout, onSwarm, onBeacon"| core
    core -->|"decisions, swarms and new scouts to send, IRouterObserver"| adapter
    adapter -.->|"IClock, IRng, ITimerScheduler, IEnergy"| core
    core --> shared
```

- **`core/`** decides: when to look for a sink, which path an event takes, how
  long a path lives, and the bytes of every message. It never sees a packet,
  only addresses and messages. It includes only the C++ standard library and
  swarm-core's `core/` (golden rules 2 and 11), so it builds and tests
  without a simulator.
- **`ns3/`** moves the packets. It turns what ns-3 reports into calls on the
  router, and the router's answers into sends, deliveries and drops.
- **swarm-core and swarm-adapter-ns3** hold what the org's protocols share:
  the ports, and the ns-3 base class with its queue and monitors.

The licences follow the layers: `core/` is `MIT OR GPL-2.0-only`, `ns3/` is
`GPL-2.0-only` ([`LICENSING.md`](../LICENSING.md)).

## Classes and ports

`core::` is `beesensor::core::`. The sections are those of
[Saleem, Ullah and Farooq, 2012](https://doi.org/10.1016/j.ins.2012.02.024).

| Class or port | File | What it does | Concept |
|---|---|---|---|
| `core::Router` | [`core/beesensor-router.h`](../core/beesensor-router.h) | One node, a sink or not: its paths, its tables and every decision | §4 |
| `core::Path` | [`core/beesensor-router.h`](../core/beesensor-router.h) | One path as its source keeps it: next hop, least energy, dance number, foragers out | §4.2.2 |
| `core::Config` | [`core/beesensor-config.h`](../core/beesensor-config.h) | The protocol constants and switches | [configuration.md](configuration.md) |
| `core::ForwardScout`, `core::BackwardScout` | [`core/beesensor-wire.h`](../core/beesensor-wire.h) | Looking for a sink; the sink's answer, which builds the path | §4.2 |
| `core::DataHeader` | [`core/beesensor-wire.h`](../core/beesensor-wire.h) | What a forager puts in front of the event it carries | §4.3 |
| `core::Swarm` | [`core/beesensor-wire.h`](../core/beesensor-wire.h) | The foragers of one path on their way back to the source | §4.4 |
| `core::Beacon` | [`core/beesensor-wire.h`](../core/beesensor-wire.h) | A source tells its neighbours it has a path (`scoutSuppression` only) | §4.2.3 |
| `ns3::beesensor::RoutingProtocol` | [`ns3/model/beesensor-routing-protocol.h`](../ns3/model/beesensor-routing-protocol.h) | The ns-3 adapter: one `core::Router` per node, its decisions carried out | none |
| `MakeControlPacket`, `DecodeControlPacket`, `AddDataHeader` | [`ns3/model/beesensor-header.h`](../ns3/model/beesensor-header.h) | The core's bytes in and out of an `ns3::Packet` | none |
| `ns3::BeeSensorHelper` | [`ns3/helper/beesensor-helper.h`](../ns3/helper/beesensor-helper.h) | Names the sinks, then installs the protocol and its monitors on nodes | none |
| the `beesensor` arm | [`ns3/helper/beesensor-bench-arms.cc`](../ns3/helper/beesensor-bench-arms.cc) | BeeSensor in sim-tools' comparison harness, with `--sink=N` only | none |

The ports are swarm-core's, declared in
[`core/swarm-ports.h`](https://github.com/swarm-routing/swarm-core/blob/main/core/swarm-ports.h):
`IClock`, `IRng`, `ITimerScheduler` and
[`IEnergy`](https://swarm-routing.github.io/swarm-core/api/classswarm_1_1core_1_1IEnergy.html),
the node's remaining battery as a fraction of a full one. In ns-3 it comes
from the reader `SetEnergyReader` was given, if any (the harness arm gives one
with `--energyJ`), else from the node's energy source. A node with neither
sends "unset", which counts as full.

## An event, from the sensor to the sink

```mermaid
sequenceDiagram
    participant App as Application (source)
    participant A as RoutingProtocol
    participant R as core::Router
    participant N as Relays and sink
    App->>A: UDP packet
    A->>R: onEvent()
    alt no path yet
        R-->>A: Broadcast (ForwardScout)
        A->>N: scout, the event inside it
        N-->>A: BackwardScout
        A->>R: onBackwardScout(): the path is stored
    else a search is running
        R-->>A: Queue
        Note over A: held until a path appears
    else a path exists
        R-->>A: Unicast (DataHeader)
        A->>N: forager: header, then the event
        N-->>A: Swarm, once the sink sends the foragers back
        A->>R: onSwarm(): the path is confirmed
    end
```

- The diagram shows the default. With `scoutSuppression` a node without a path
  first looks for a neighbour that has announced one with a beacon and sends
  the event to it. If a neighbour has just sent a scout of its own and this
  node has no search running, the event waits for a beacon, up to
  `suppressionWait` after the last such scout; a beacon that arrives in that
  time releases it, though the node itself has no path. In every other case
  the node broadcasts a scout, unless its own last one is less than
  `scoutTimeout` old: then the event waits for that search.
- The event that starts a search travels inside the scout, and the first
  copy to reach the sink delivers it.
- Held events wait in the base class's queue, which can drop them for their
  age or for want of room. The adapter tells the router what is left before
  each new event.
- A relay looks the path up by its number and passes the forager on. It
  drops one whose path it no longer knows.
- The adapter carries UDP only, and only events that fit one frame; it drops
  anything else a node sends.

## Timers and memory

The router starts no threads and reads no clock of its own: every timer goes
through `ITimerScheduler`, at most one per purpose. Every table has a cap, and
the sizes and lifetimes are in [configuration.md](configuration.md). When a
node goes down the adapter drops its router; when it comes back it starts with
a new, empty one.

## On the wire

Every message starts with a version byte (now 2) and a kind byte, and is
little-endian. The fields and sizes are listed at the top of
[`core/beesensor-wire.h`](../core/beesensor-wire.h). Control messages use UDP
port 5547. A message with a wrong version, an
unknown kind or too few bytes is dropped.

## Decisions

Which rules come from the paper and which are this repository's:
[fidelity.md](fidelity.md). Decisions about the repository itself:
[adr/](adr/README.md).
