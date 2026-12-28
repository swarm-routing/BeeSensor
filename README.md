# BeeSensor

<!-- org-sync:begin badges -->
| Group | Badges |
| --- | --- |
| Build | [![CI](https://github.com/swarm-routing/BeeSensor/actions/workflows/ns3.yml/badge.svg)](https://github.com/swarm-routing/BeeSensor/actions/workflows/ns3.yml) [![Built on: ns3-dev](https://img.shields.io/badge/built%20on-ns3--dev%20image-blue?logo=docker)](https://github.com/orgs/swarm-routing/packages/container/package/ns3-dev) |
| Quality | [![Quality Gate Status](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_BeeSensor&metric=alert_status)](https://sonarcloud.io/summary/new_code?id=swarm-routing_BeeSensor) [![Bugs](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_BeeSensor&metric=bugs)](https://sonarcloud.io/summary/new_code?id=swarm-routing_BeeSensor) [![Security Rating](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_BeeSensor&metric=security_rating)](https://sonarcloud.io/summary/new_code?id=swarm-routing_BeeSensor) [![Maintainability Rating](https://sonarcloud.io/api/project_badges/measure?project=swarm-routing_BeeSensor&metric=sqale_rating)](https://sonarcloud.io/summary/new_code?id=swarm-routing_BeeSensor) [![codecov](https://codecov.io/gh/swarm-routing/BeeSensor/branch/main/graph/badge.svg)](https://codecov.io/gh/swarm-routing/BeeSensor/tree/main) [![CodeRabbit Pull Request Reviews](https://img.shields.io/coderabbit/prs/github/swarm-routing/BeeSensor?utm_source=oss&utm_medium=github&utm_campaign=swarm-routing%2FBeeSensor&labelColor=171717&color=FF570A&link=https%3A%2F%2Fcoderabbit.ai&label=CodeRabbit+Reviews)](https://coderabbit.ai) |
| Release | [![Release](https://img.shields.io/github/v/release/swarm-routing/BeeSensor?sort=semver&cacheSeconds=1800)](https://github.com/swarm-routing/BeeSensor/releases) [![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.24835521.svg)](https://doi.org/10.5281/zenodo.24835521) [![Cite](https://img.shields.io/badge/cite-CITATION.cff-blue)](CITATION.cff) [![Licence: GPL-2.0-only, core/ MIT OR GPL-2.0-only](https://img.shields.io/badge/licence-GPL--2.0--only%2C%20core%2F%20MIT%20OR%20GPL--2.0--only-blue)](LICENSING.md) |
| Trust | [![OpenSSF Scorecard](https://api.securityscorecards.dev/projects/github.com/swarm-routing/BeeSensor/badge)](https://scorecard.dev/viewer/?uri=github.com/swarm-routing/BeeSensor) [![OpenSSF Best Practices](https://www.bestpractices.dev/projects/17066/badge)](https://www.bestpractices.dev/projects/17066) |
| Stack | [![C++23](https://img.shields.io/badge/C%2B%2B-23-blue?logo=cplusplus)](AGENTS.md) [![Runs on ns-3](https://img.shields.io/badge/runs%20on-ns--3-informational)](https://www.nsnam.org) |
| Community & docs | [![Colony Arena: BeeSensor](https://img.shields.io/badge/Colony%20Arena-project%20page-orange)](https://swarm-routing.github.io/projects/BeeSensor/) [![Open RCAPA](https://img.shields.io/github/issues/swarm-routing/BeeSensor/rcapa?label=open%20RCAPA&color=blue)](https://github.com/swarm-routing/BeeSensor/blob/main/docs/rcapa/README.md) [![Conventional Commits](https://img.shields.io/badge/Conventional%20Commits-1.0.0-yellow)](https://www.conventionalcommits.org) |
<!-- org-sync:end badges -->

BeeSensor is a routing protocol for wireless sensor networks modelled on honeybees, from [Saleem, Ullah and Farooq, 2012](https://doi.org/10.1016/j.ins.2012.02.024): many battery-powered sensors send their readings to one collecting node, the sink, over several paths, and paths with more battery left carry more.
This repository implements it as a simulator-free `core/` (C++23) and the ns-3 module `beesensor`, on [`swarm-core`](https://github.com/swarm-routing/swarm-core).
It is for researchers who study or compare energy-aware sensor routing, and for anyone who wants to embed the algorithm without a simulator. It descends from [BeeAdHoc](https://github.com/swarm-routing/BeeAdHoc), a protocol of the same group for mobile ad hoc networks.

## Status

- **Released:** v0.1.0 (2026-12-04), an early version. Its package holds `core/` only; the ns-3 module is built from this repository.
- **Works:** finding paths to a sink, spreading data over them by remaining battery, and dropping paths that stop answering. Two mechanisms of the paper are switches, off by default.
- **Not shown yet:** that it behaves as the paper reports. The maintainer has not yet reviewed the [comparison with the paper](docs/fidelity.md), and no run has reproduced one of its results. No number from this code counts as a benchmark result.
- **Not implemented:** the paper's network with long-range relay nodes (its section 6).

The plan: [docs/roadmap.md](docs/roadmap.md).

## Quick start

With `git`, `make` and Docker on Linux x64, simulate 16 battery-powered sensors in a 4 by 4 grid in ns-3, 15 of them sending readings to the sink in one corner:

```bash
git clone https://github.com/swarm-routing/BeeSensor.git && cd BeeSensor
make swarm-adapter   # clones the ns-3 module swarm-core next to this checkout, at the pinned release
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "beesensor-example --seed=1 --side=4 --time=60" \
    swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
```

After the build it prints one line per sensor and a total, the same on every run with the same seed:

```text
##FLOW## src=10.1.0.15 dst=10.1.0.1 tx=27 rx=27
##FLOW## src=10.1.0.16 dst=10.1.0.1 tx=27 rx=27
##TOTAL## protocol=beesensor nodes=16 tx=405 rx=399 pdr=0.9852 sources_with_path=15 min_energy=0.5063
```

`pdr` is the share of readings that arrived, `min_energy` the emptiest battery at the end (1 is full).

To use `core/` from CMake: [docs/install.md](docs/install.md). Building, testing and the comparison harness: [docs/development.md](docs/development.md).

## How it works

```mermaid
sequenceDiagram
    participant S as Sensor
    participant A as Relay
    participant K as Sink
    S->>A: forward scout, a broadcast with the first reading inside
    A->>K: forward scout, repeated
    K-->>A: backward scout: builds the path
    A-->>S: backward scout, with the path's lowest battery
    S->>A: forager: a reading
    A->>K: forager
    K-->>A: swarm: the foragers return together
    A-->>S: swarm, with the path's lowest battery now
```

**Finding a path.** A sensor with a reading and no path broadcasts a forward scout that carries the reading. Nodes near it always repeat the scout, nodes further away only with some probability. The sink answers with a backward scout per neighbour the scout came from, so a sensor can get several paths that share no relay.

**Choosing one.** Each path gets a score, its dance number, from the emptiest battery on it and the readings waiting. Readings are spread over the paths in proportion to their scores.

**Keeping it.** There are no periodic control packets and no error messages. The sink collects the foragers of a path and sends them back as one swarm. By default a path whose foragers do not return in time is dropped; with `PathRemovalByDance` it is dropped once it has used up its score and no swarm has returned in time. When no path is left, the next reading, or one already waiting, starts a new search.

In full: [docs/architecture.md](docs/architecture.md).

## Configuration

What a first user changes, as attributes of `ns3::beesensor::RoutingProtocol`:

- the sink: `BeeSensorHelper::SetSinks` in the scenario. Without one, no path is ever found.
- `ScoutSuppression` (default `false`): a sensor waits while a neighbour is searching, then sends its readings through that neighbour.
- `PathRemovalByDance` (default `false`): a path takes only as many readings as its score, until a swarm returns.
- `BroadcastJitter` (default `10ms`): the longest random wait before a scout is broadcast.

The Quick start's run with the first switch on, from the same directory:

```bash
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "beesensor-example --seed=1 --side=4 --time=60 --ns3::beesensor::RoutingProtocol::ScoutSuppression=true" \
    swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
```

Every parameter, its default and where it comes from: [docs/configuration.md](docs/configuration.md).

## Documentation

| Page | What it answers |
|---|---|
| [docs/README.md](docs/README.md) | The map of every page. |
| [docs/architecture.md](docs/architecture.md) | The layers and ports, each class with its file. |
| [docs/configuration.md](docs/configuration.md) | Every parameter: default, unit, source. |
| [docs/fidelity.md](docs/fidelity.md) | What matches the paper, and every deviation. |
| [docs/install.md](docs/install.md) | Installing `core/` and the ns-3 module. |
| [Project page](https://swarm-routing.github.io/projects/BeeSensor/) | The project on the org's site. |

<!-- org-sync:begin develop -->
## Develop

New here? [docs/development.md](docs/development.md) is the developer guide:
the tools to install, how to get the code and its dependencies, how to
build, test, run and lint it, the Docker images, what CI checks and how to
read a red run. How changes are proposed, reviewed and released is the org's
[CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md).
Where this repository sits among the org's layers and hosts:
[the org's architecture](https://github.com/swarm-routing/.github/blob/main/docs/architecture.md).
Whether a regression here gets an RCAPA (root cause analysis with corrective
and preventive actions), and how: [docs/rcapa/README.md](docs/rcapa/README.md).
<!-- org-sync:end develop -->

<!-- org-sync:begin citing -->
## Releases & citing

Versions follow [SemVer](https://semver.org) ([CHANGELOG.md](CHANGELOG.md)). Each release is listed under [Releases](https://github.com/swarm-routing/BeeSensor/releases), built by the org's release workflow and archived on [Zenodo](https://zenodo.org) with its own DOI.

To cite this repository, use the “Cite this repository” button (from [CITATION.cff](CITATION.cff)):

| DOI | resolves to |
|---|---|
| [`10.5281/zenodo.24835521`](https://doi.org/10.5281/zenodo.24835521) | **concept DOI**: always the latest release. This is the badge above, and the right citation when you mean this project. |

Each release also has its own **version DOI**, listed on [its Zenodo record](https://doi.org/10.5281/zenodo.24835521): cite that one when you reproduce a number measured at that release.

Please also cite the work it builds on:

- M. Saleem, I. Ullah, M. Farooq, *BeeSensor: An energy-efficient and scalable routing protocol for wireless sensor networks*, Information Sciences 200, pp. 38–56, 2012, [doi:10.1016/j.ins.2012.02.024](https://doi.org/10.1016/j.ins.2012.02.024). The version this repository implements: the full protocol and its WSN evaluation, the primary source of docs/fidelity.md.

What this implementation reproduces from its sources, and every deliberate deviation, is in [docs/fidelity.md](docs/fidelity.md).

Using it in your work? Contributions are welcome, and citing the DOI helps just as much.
<!-- org-sync:end citing -->

## Epics

<!-- epics:begin -->
<!-- Generated by swarm-routing/.github tools/epics/epics.py from the issues labelled `epic`; edit the issues, then re-run it. -->

What is planned and in progress here: the issues labelled [`epic`](https://github.com/swarm-routing/BeeSensor/issues?q=label%3Aepic). An epic's open sub-issues carry a `priority:*` and a `model:*` label, so a contributor or an AI agent can pick one up ([how issues work](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md#issues)). The whole org's plan: the [roadmap](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md#epics).

| Epic | Status | Sub-issues closed |
|------|--------|-------------------|
| [#3](https://github.com/swarm-routing/BeeSensor/issues/3) Bootstrap BeeSensor protocol on swarm-core (ConvergecastScorer, fidelity, WSN battery-drain benchmarks) | In progress | 5 / 6 |
| [#40](https://github.com/swarm-routing/BeeSensor/issues/40) core/: BeeSensor's simulator-free C++ core on swarm-core (package beesensor-core) | In progress | 3 / 3 |

<!-- epics:end -->

## Licence

GPL-2.0-only, with `core/` MIT OR GPL-2.0-only: see [LICENSING.md](LICENSING.md).
