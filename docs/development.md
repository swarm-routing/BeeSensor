# Developer guide

BeeSensor is planned (swarm-routing/.github#672): no code is here yet, only the
org's templates and settings. This guide says what runs today; each section
grows with the code. What it will hold: the C++23 `core/` (plain CMake) and the ns-3 module in `ns3/`, built in an `ns3-dev` container.

## Prerequisites

GNU Make, git, Python 3.11 or newer (the org tooling `make check` fetches),
and Docker for `make shell`. Nothing else until code lands.

## Get the code

```bash
git clone https://github.com/swarm-routing/BeeSensor.git
cd BeeSensor
```

No submodules. The ns-3 build needs swarm-routing/swarm-adapter-ns3 beside this
checkout (`../swarm-adapter-ns3`) at the tag `.github/workflows/ns3.yml` names;
`make build` and `make test` clone it there when it is missing.

## Dependencies

None yet. `make check` fetches swarm-routing/.github's tooling into
`~/.cache/swarm-routing/dotgithub` (the licence-header gate and org-sync).

## Build

`make build` builds the ns-3 contrib module `beesensor` (`ns3/`, which compiles
`core/` as well) in the `ns3-dev` image, on swarm-adapter-ns3; `make test` runs
`core/`'s tests alone (`make core-test`), then the `beesensor` ns-3 suite (the
core's tests as ns-3 test cases, and the packet codec's roundtrip and fuzz).
Both need Docker.

## Test

`make check` is the gate today: lint, test, licence headers and the
org-sync check, as CI runs them.

```bash
make check
```

## Run

`ns3/examples/beesensor-example.cc`: a static grid of sensors on 802.11b,
each on a battery, every node but the sink sending a small UDP reading to
the sink at node 0. It prints one `##FLOW##` line per source and a
`##TOTAL##` line (PDR, sources holding a path, the lowest battery); a fixed
`--seed` gives byte-identical output (CI's determinism leg runs it twice).
`make build` builds in a container that is removed afterwards, so build and
run in one: the same mounts as `make build` (after it has cloned
`../swarm-adapter-ns3`), with `ns3-build-contrib --run`:

```bash
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
  ghcr.io/swarm-routing/ns3-dev:latest-debug ns3-build-contrib \
  --run "beesensor-example --seed=1 --side=4 --time=60" \
  swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
```

The benchmark scenario is sim-tools' WSN convergecast family (AGENTS.md
rule 13); the example only shows the module working.

## Docker and dev containers

`make shell` opens a shell in the `ghcr.io/swarm-routing/ns3-dev` image
with this repository at `/src`. There is no `.devcontainer/`.

## Lint and format

`make lint` (clang-format on any C++ files) and `make format`. Licence
headers: `make headers`, the org's `check-headers` gate.

## CI map

| Workflow | What it checks | Required |
| --- | --- | --- |
| `ns3.yml` | `ns3/` in `ns3-dev` (debug, sanitized), strict warnings, clang-format, coverage, determinism | yes (`ci / ns-latest debug`, `ci / ns-latest sanitized`, `ci / format`) |
| `org-sync.yml` | the org-managed files match the pinned templates | yes (`check / org-sync`) |
| `licence.yml` | SPDX headers and the licence texts | yes (`headers / licence`) |
| `pr-title.yml` | the PR title is a lowercase Conventional Commit | yes (`title / title`) |
| `review-gate.yml` | CodeRabbit has reviewed the PR | yes (`review / coderabbit`) |
| `dco.yml` | an outside contributor signed off | no |
| `scorecard.yml`, `bestpractices-evidence.yml` | OpenSSF Scorecard; best-practices evidence | no |
| `settings-apply.yml`, `epics-changed.yml` | nudge the org's repo-settings and epic lists | no |

The required checks are the ones the `main` ruleset lists (`gh api
repos/swarm-routing/BeeSensor/rules/branches/main`), applied from
`.github/org-sync.toml` `[settings]`.

## Release

Nothing is released yet. A version is cut as
[CONTRIBUTING "Cutting a release"](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md#cutting-a-release)
says, once a `release.yml` and a ladder in `docs/roadmap.md` exist.

## Troubleshooting

- `make check` fails fetching the org tooling: it needs network access to
  github.com.
