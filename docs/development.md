# Developer guide

BeeSensor is a C++23 protocol core (`core/`, plain CMake, no simulator) and
an ns-3 module on top of it (`ns3/`). This page shows how to set up, build,
test and lint both, and what CI checks on a pull request. The rules a change
must keep are in [AGENTS.md](../AGENTS.md) ("Golden rules"); how issues and
pull requests work is in the org's
[CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md).
What the protocol does and how sure that is: [architecture.md](architecture.md)
and [fidelity.md](fidelity.md).

## Prerequisites

| Tool | Version | Needed for |
| --- | --- | --- |
| Linux or macOS, `git`, `make`, `curl` | any recent | everything |
| C++ compiler with C++23 | GCC 13 or Clang 17 or newer (CI: GCC 13.3 on Ubuntu 24.04) | `core/` alone |
| CMake | 3.20 or newer (CI: 3.28) | `core/` alone |
| Docker | any recent; about 4 GB free for the debug image, 8 GB more for the sanitized one | the ns-3 module |
| clang-format | 18 (`clang-format-18`) | formatting |
| Python | 3.11 or newer | org-sync, campaigns |

You do not install ns-3: the module builds inside the org's prebuilt image
`ghcr.io/swarm-routing/ns3-dev` (ns-3 3.49 today), pulled on first use.

## Get the code

The ns-3 build also needs swarm-routing/swarm-adapter-ns3 (the ns-3 module
`swarm-core`) next to this repository, at the tag `dependencies:` in
`.github/workflows/ns3.yml` names. `make build` and `make test` clone it there
when it is missing; by hand:

```bash
git clone https://github.com/swarm-routing/BeeSensor.git
git clone --branch "$(sed -n 's#^ *swarm-core=swarm-routing/swarm-adapter-ns3@\(v[^ :]*\).*#\1#p' BeeSensor/.github/workflows/ns3.yml | head -1)" \
    https://github.com/swarm-routing/swarm-adapter-ns3.git
# only for the comparison harness ("Run"): sim-tools at the release ns3.yml names
git clone --branch "$(sed -n 's#.*routing-bench=swarm-routing/sim-tools@\(v[^:]*\):.*#\1#p' BeeSensor/.github/workflows/ns3.yml | head -1)" \
    https://github.com/swarm-routing/sim-tools.git
cd BeeSensor
```

The three checkouts sit side by side. There are no submodules.

## Dependencies

- **swarm-core's `core/`** (the shared primitives), for `core/` alone.
  `swarm-core.lock` names the release. There are two ways to get it:
  - **Nothing to set up:** `make core-test` fetches that release into
    `~/.cache/swarm-routing/` and builds on it.
  - **vcpkg, as CI does:** `vcpkg.json` and `vcpkg-configuration.json` pin the
    same release as a port. Set vcpkg up once, and set `VCPKG_ROOT` in every
    shell you build in:

    ```bash
    git clone https://github.com/microsoft/vcpkg.git "$HOME/vcpkg"
    "$HOME/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
    export VCPKG_ROOT="$HOME/vcpkg"
    ```

  To work against a local, unreleased swarm-core, leave `VCPKG_ROOT` unset and
  pass `SWARM_CORE_DIR=/path/to/swarm-core/core` to `make core-test`.
- **ns-3**: from the `ns3-dev` image. The module also needs swarm-adapter-ns3
  and, for the harness arm, sim-tools' `routing-bench` (both above).

Nobody edits the lock or the vcpkg pins by hand: the org bot opens the bump
pull request. The convention is AGENTS.md "How this repository gets swarm-core
and ns3-tools".

## Build

`core/` alone, with vcpkg:

```bash
cmake -S core -B build/core -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/core -j
```

The ns-3 module, inside the `ns3-dev` image (the checkouts are mounted
read-only; only the contrib modules compile):

```bash
make build    # SWARM_ADAPTER_NS3=/path/to/checkout uses another swarm-adapter-ns3
# the same command written out:
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --strict-warnings --quality-modules beesensor swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
```

## Test

| What | Command | CI |
| --- | --- | --- |
| `core/` unit tests and the protocol contract suite | `make core-test` | `core` (core.yml) |
| `core/` under ASan + UBSan (needs `VCPKG_ROOT`) | `cmake -S core -B build/sanitized -DCMAKE_BUILD_TYPE=Debug -DBEESENSOR_CORE_SANITIZE=ON -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" && cmake --build build/sanitized -j && ctest --test-dir build/sanitized --output-on-failure --no-tests=error` | `core` |
| `core/` as its vcpkg port is built, Release with `-fPIC` (needs `VCPKG_ROOT`) | `cmake -S core -B build/release -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS=-fPIC -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" && cmake --build build/release -j && ctest --test-dir build/release --output-on-failure --no-tests=error` | `core` |
| `core/` tests, then the ns-3 suites (`test.py -s beesensor` and swarm-core's), strict warnings as errors | `make test` | `ci / ns-latest debug` |
| the same on the sanitized image | `make test NS3_IMAGE=ghcr.io/swarm-routing/ns3-dev:latest-sanitized` | `ci / ns-latest sanitized` |

A passing suite prints `1 of 1 tests passed` for each module. CI also runs,
on the image only: the delivery smoke (`routing-compare`, see "Run"), the
determinism gate (`beesensor-example` twice with one seed, byte-identical),
coverage for Codecov and SonarQube Cloud (report-only), and, weekly and on
`main`, a canary leg on the dependencies' `main` (it never fails the run).

## Run

The module's example is a static grid of battery-powered sensors on 802.11b.
Every node but the sink (node 0) sends it a small UDP reading. It prints one
`##FLOW##` line per source and a `##TOTAL##` line; a fixed `--seed` gives
byte-identical output:

```bash
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "beesensor-example --seed=1 --side=4 --time=60" \
    swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3
```

The harness arm: `routing-compare`, from sim-tools, runs `beesensor` on a
scenario and prints the `##RUN##` line (delivery ratio, delay, overhead). This
is CI's smoke; the arm needs `--sink`, as BeeSensor only collects data at one
sink, and with `--BeeSensorBenchRequireDelivery=1` a run that delivers nothing
fails:

```bash
docker run --rm -v "$PWD:/src/beesensor:ro" -v "$PWD/../swarm-adapter-ns3:/src/swarm-adapter-ns3:ro" \
    -v "$PWD/../sim-tools:/src/sim-tools:ro" ghcr.io/swarm-routing/ns3-dev:latest-debug \
    ns3-build-contrib --run "routing-compare --nNodes=20 --time=30 --runs=1 --sink=0 --pause=1000 --protocols=beesensor --BeeSensorBenchRequireDelivery=1" \
    swarm-core=/src/swarm-adapter-ns3 routing-bench=/src/sim-tools/ns3/routing-bench beesensor=/src/beesensor/ns3
```

Paired comparisons over many seeds run on GitHub Actions, through
`benchmark-cell.yml` and sim-tools' `ns3-campaign`. The plans are in
`tools/bench/campaigns/`: `smoke.yaml` compares a pull request's head with its
base, `switch-ab.yaml` the two default-off switches. Nothing starts them by
itself: for a change to `core/` or `ns3/`, copy `smoke.yaml` with a new
`generation` and the two commits, then dispatch it. The procedure is AGENTS.md
"Build & verify"; dispatching needs write access to this repository.

## Docker and dev containers

`make shell` opens an interactive shell in the `ns3-dev` debug image with
this checkout at `/src`; ns-3 is at `/opt/ns-3`, and `ns3-build-contrib
--help` lists the build options. Set `NS3_IMAGE` for another profile. The
images are described in swarm-routing/sim-containers ("Which image"). There is
no `.devcontainer/` here.

## Lint and format

`make lint` and `make format` run `clang-format-18` with the org's style file,
as CI does. The org tools they need are fetched into
`~/.cache/swarm-routing/`:

```bash
make lint             # check, as CI's format step
make format           # fix
make headers          # licence headers, and core/ includes only the standard library and swarm-core's core/
make org-sync-check   # the org-managed files match the org templates
make check            # lint, both test levels, headers and org-sync together
```

## CI map

| Workflow | Job (check name) | What it checks | Required |
| --- | --- | --- | --- |
| `ns3.yml` | `ci / ns-latest debug`, `ci / ns-latest sanitized` | the module builds with strict warnings on the swarm-adapter-ns3 and sim-tools releases, the test suites pass, the delivery smoke, determinism | yes |
| `ns3.yml` | `ci / format` | clang-format 18 | yes |
| `ns3.yml` | `codecov` | coverage upload | no (report-only) |
| `core.yml` | `core` | `core/` alone: debug and sanitized tests, warnings as errors, clang-tidy, and the CMake package `beesensor-core`, on swarm-core's vcpkg port | yes |
| `licence.yml` | `headers / licence` | licence headers, and what `core/` includes | yes |
| `swarm-core-pin.yml` | `swarm-core / pin` | `swarm-core.lock`, `vcpkg.json` and the registry baseline name one release | yes |
| `ns3-image-pin.yml` | `ns3-image / pin` | the pinned ns-3 images | yes |
| `org-sync.yml` | `check / org-sync` | the org-managed files match the templates | yes |
| `pr-title.yml` | `title / title` | the PR title is a lowercase Conventional Commit | yes |
| `review-gate.yml` | `review / coderabbit` | CodeRabbit has reviewed the PR | yes |
| `api-docs.yml` | `doxygen / doxygen` | the class documentation builds | no |
| `dco.yml` | `dco / dco` | sign-off on outside contributions | no |
| `scorecard.yml`, `bestpractices-evidence.yml`, `security-autofix.yml`, `settings-apply.yml`, `epics-changed.yml` | | org upkeep: security, settings, epic lists | no |

The required checks are the ones the `main` ruleset lists: `gh api
repos/swarm-routing/BeeSensor/rules/branches/main`. `main` merges through a
merge queue, so a pull request is merged by enabling auto-merge.

## Release

Releases follow the org procedure: [CONTRIBUTING "Cutting a release"](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md#cutting-a-release).
Here `release.yml` is dispatched with `dry-run`, then `bump`; merging the
bot's `chore(release): bump version A to B` PR tags the version and publishes
`beesensor-<ver>.tar.gz` (`make dist` builds it locally). A release is cut on
the maintainer's request only; what each must show is [roadmap.md](roadmap.md).

## Troubleshooting

- **`core/` does not find `swarm-coreConfig.cmake`.** The first configure ran
  without the vcpkg toolchain, and the build directory remembers that: set
  `VCPKG_ROOT` (see "Dependencies"), delete the directory and configure again.
  Or use `make core-test`, which needs no vcpkg.
- **The first `core/` configure or `make core-test` fails offline.** Both
  download swarm-core, and without `VCPKG_ROOT` `make core-test` does so on
  every run. With a swarm-core checkout already on the machine, plain CMake
  needs no network:

  ```bash
  cmake -S core -B build/core-offline -DCMAKE_BUILD_TYPE=Debug -DSWARM_CORE_DIR=/path/to/swarm-core/core
  cmake --build build/core-offline -j
  ctest --test-dir build/core-offline --output-on-failure --no-tests=error
  ```

- **The ns-3 build fails on a swarm-core symbol that CI does not complain
  about.** Your `../swarm-adapter-ns3` is not at the tag `ns3.yml` names
  (`make build` warns); check out that tag.
- **A warning fails the build.** `--strict-warnings` turns warnings in this
  module's sources into errors (ns-3's and swarm-core's headers are exempt).
- **`routing-compare` refuses to run `beesensor`.** Pass `--sink=0`.
- **Docker on Apple silicon is slow or fails with an exec format error.** The
  `ns3-dev` images are `linux/amd64` only; `make shell PLATFORM=linux/amd64`.
- **`make lint`, `make headers` or `make org-sync-check` fails to fetch.** The
  org tools need network access to github.com.
- **The determinism gate fails.** Something reaching the output depends on
  wall-clock time, libc `rand()` or unordered-container order (golden rule 5).
