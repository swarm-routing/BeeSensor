# AGENTS.md — guide for AI coding agents

Operational guide for LLM agents working in `swarm-routing/BeeSensor`. Read this
before changing anything. Org-wide conventions:
[`swarm-routing/.github` CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md). Shape and rules mirror
[AntHocNet's AGENTS.md](https://github.com/swarm-routing/AntHocNet/blob/main/AGENTS.md), the source repository.

## What this repo is

**Status: `core/` v0, from public secondary sources.** ROADMAP decision 23 is lifted for setup and a building, tested skeleton ([maintainer, 2026-11-24](https://github.com/swarm-routing/.github/issues/881#issuecomment-7147054971); org [ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md), decision 23 as amended). Both BeeSensor papers are closed-access, so `docs/fidelity.md` and the `core/` built on it are a **v0 from public secondary sources** ([maintainer, 2026-11-24](https://github.com/swarm-routing/.github/issues/881#issuecomment-7147077907)). The anchor gate stays open and no claim of paper fidelity is made. The first release, v0.1.0, is cut on the maintainer's word (2026-12-04, #113) before the comparator gates: v0 from public secondary sources, not through org rule 6's gates, and no number from it counts as a benchmark result (its notes in `CHANGELOG.md`).

BeeSensor (Saleem, Ullah & Farooq, [Information Sciences 200, 2012](https://doi.org/10.1016/j.ins.2012.02.024); first published at [EvoWorkshops 2007](https://doi.org/10.1007/978-3-540-71805-5_9)), the honeybee-inspired, energy-aware routing protocol for wireless sensor networks, as a standalone swarm routing protocol: many-to-one convergecast to a sink, scored through swarm-core's energy port (`IEnergy`). It comes from the same group and lineage as BeeAdHoc (swarm-routing/BeeAdHoc), adapted from MANETs to sensor networks.

```
core/       simulator-agnostic algorithm + unit tests (no simulator headers; MIT OR GPL-2.0-only, core/LICENSE),
            on swarm-core's dual-licensed core/ through its vcpkg port; installs as the CMake package beesensor-core
  beesensor-config.h   the v0 constants, each citing its docs/fidelity.md row
  beesensor-wire.*     forward/backward scout, swarm and forager header: versioned, little-endian (rule 3)
  beesensor-router.*   per-node state and decisions (packer, scouts, foragers, swarms; ports in, RouteDecisions out)
  test/                plain CMake + ctest: wire roundtrip/fuzz, each rule, end to end on small topologies; test-contract.cc:
                       swarm-core's protocol contract suite (testbench/swarm-contract-tests.h), its own ctest case, core only (#196)
ns3/        the ns-3 contrib module `beesensor` (GPL-2.0-only), compiling core/ on swarm-core
  model/               the header and the adapter (beesensor-routing-protocol.*: SwarmRoutingBase carrying out the core's
                       decisions; PathRemovalByDance and ScoutSuppression attributes, default off)
  helper/              the helper and beesensor-bench-arms.cc, the `beesensor` arm of sim-tools' routing-compare
  examples/, test/     beesensor-example.cc; the `test.py -s beesensor` suite
docs/       fidelity.md (the paper-fidelity sheet), references.bib, roadmap.md (the release ladder), adr/, rcapa/
tools/bench/campaigns/   campaign plans: smoke.yaml (the change-test smoke against the base, WSN convergecast wsn-49),
                         switch-ab.yaml (the A/B of the two default-off switches, #126)
.github/workflows/benchmark-cell.yml   one benchmark cell at a pinned source_sha (reusable-benchmark-cell.yml, build mode); dispatched by ns3-campaign
```

## Build & verify

```bash
make help    # the org's standard target names: build, test, lint, format, check, clean, shell, ci
make check   # the local gates: lint, test, licence headers, org-sync (CI also checks the PR title and the review gate)
```

Benchmarks (#129, swarm-routing/.github#156): change tests, switch A/Bs
(#126) and the anchor run here, released versions in swarm-routing/benchmarks
(its ADR-0002). `.github/workflows/benchmark-cell.yml` is a thin caller of
swarm-routing/.github's `reusable-benchmark-cell.yml` in build mode: each cell
checks out its `source_sha`, builds `beesensor` with swarm-adapter-ns3 at the
commit of the release `ns3.yml` names (built on the swarm-core release
`swarm-core.lock` names) and routing-bench at a pinned sim-tools commit (one
carrying the WSN convergecast family, swarm-routing/sim-tools#484) on the
ns3-dev image given by digest, and runs `routing-compare`. Both are the org's
shared pins (maintainer decision 2026-12-08, swarm-routing/.github#1197):
routing-bench at sim-tools `c0b3238`, and every plan's `image` the ns-3.49
optimized build `ghcr.io/swarm-routing/ns3-dev@sha256:adf4c856…b79b6b`, by
digest, never a rolling tag. Campaign plans live
in `tools/bench/campaigns/` and run through `ns3-campaign`
(swarm-routing/sim-tools `python/ns3_tool/change_plan.py`; its docstring is the
plan format). Every plan runs on the WSN convergecast family (golden rule 13;
sim-tools `scenarios/wsn-convergecast/`, `docs/families/wsn-convergecast.md`):
its cells' flags verbatim, the battery included (`--energySource=1`).
`smoke.yaml` is the change-test smoke: BeeSensor at a PR's head against its
base, cell `wsn-49`, 20 paired seeds. For a PR that changes `core/` or `ns3/`,
copy it with a new `generation` and the PR's base and head commits in `pins`,
then:

```bash
pip install pyyaml                                    # a YAML plan needs PyYAML
C="python3 ../sim-tools/python/ns3_tool/campaign.py"   # or ns3-campaign (pip install ../sim-tools/python)
$C plan P.yaml                                        # every job; dispatches nothing
$C dispatch P.yaml --cap 4                            # resumable: re-run until every label is logged
$C status P.yaml --brief                              # poll lightly (15 min)
G=$(python3 -c 'import sys,yaml; print(yaml.safe_load(open(sys.argv[1]))["generation"])' P.yaml)
$C collect P.yaml --out ".campaign/$G/cells"          # rejects a cell whose ##PROV## is not its pin or the campaign's one dependency set
$C verdicts P.yaml --dir ".campaign/$G/cells"         # head minus base, paired 95 % CI per cell
```

and put the `verdicts` lines in the PR (no hand numbers, sim-tools rule 13).
The dependency commits come from `benchmark-cell.yml` at the dispatch ref
(`main`), not from the plan, and `collect` also rejects a cell whose
`##PROV## modules=` dependency commits are not the one set the campaign's
cells recorded first: do not merge a change to that file's `dependencies`
while a campaign is in flight, or its later cells are rejected. State lives in
`.campaign/<generation>/` (git-ignored); a cell's artifact is kept 7 days.

<!-- org-sync:begin dependencies -->
## How this repository gets swarm-core and ns3-tools

- **swarm-core's `core/`**: through vcpkg in manifest mode (swarm-routing/.github#489),
  so CI builds against the published port. `vcpkg.json` depends on `swarm-core`
  and pins its version and port-version with an `overrides` entry;
  `vcpkg-configuration.json` takes the port from
  [swarm-routing/vcpkg-registry](https://github.com/swarm-routing/vcpkg-registry)
  at a `baseline` commit (the port's version and the SHA512 of its release
  asset) and vcpkg's helper ports from the builtin registry.
  `core/CMakeLists.txt` calls `find_package(swarm-core CONFIG REQUIRED)`
  (imported target `swarm::core`); configure it with the vcpkg toolchain,
  `-DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"`.
  The core CI job sets vcpkg up with swarm-routing/.github's `setup-vcpkg`
  action (the tool at a pinned commit, the binary cache on the org's GitHub
  Packages NuGet feed; the job needs `packages: write`).
- **The ns-3 build and the lock**: vcpkg has no ns-3 port, so the ns-3 build
  keeps the release tag. `swarm-core.lock` names that release (repository,
  tag, the commit the tag names, version, and the SHA256 of
  `swarm-core-<ver>.tar.gz` from the release's `SHA256SUMS`); the `Makefile`
  and the ns-3 dependency name its tag; `core-deps` (the licence boundary is
  pinned by commit, org rule 2) and a benchmark cell's dependency (its build
  mode takes a commit) name the commit the tag names.
- **One version**: the `swarm-core / pin` check (swarm-routing/.github
  `tools/checks/check-swarm-core-pin.py`, vcpkg mode) verifies the lock against
  the release, that the override pins the lock's version, and that the
  registry baseline is a commit on the registry's `main` holding exactly that
  version and port-version; it reports a newer swarm-core release
  (swarm-routing/.github#586: a warning on a PR or a merge group, red on
  `main` only while org-bot's bump PR is open).
- **Bumping**: never by hand. org-bot's `swarm-core-pin` task opens one PR
  (`org-bot/swarm-core-pin`) that writes the lock from the new release, moves
  the tag and its commit on every line above, the override, and the registry
  baseline to the registry's `main`, once that `main` holds the release (its
  port PR merged; until then it waits). Between releases nothing moves.
- **The ns-3 canary**: `dependencies` of `reusable-ns3-ci.yml` names release
  tags; `canary-dependencies` names `@main`, one non-blocking leg on push,
  schedule and dispatch, never on a PR (swarm-routing/.github#411). A red
  canary on `main` means the next release of a dependency needs work here.
- **Working against an unreleased swarm-core**: `-DSWARM_CORE_DIR=<checkout>/core`
  builds `core/` on a local checkout instead of the port (development only).
<!-- org-sync:end dependencies -->

## Golden rules (invariants — do not break)

Org-wide (1–9), then this repo's own.

<!-- org-sync:begin org-rules -->
1. **Licensing per directory, as AntHocNet** ([`LICENSING.md`](LICENSING.md);
   AntHocNet [LICENSING.md](https://github.com/swarm-routing/AntHocNet/blob/main/LICENSING.md),
   [ADR-0028](https://github.com/swarm-routing/AntHocNet/blob/main/docs/adr/0028-core-is-dual-licensed.md)). A
   simulator-free `core/` and the standalone tooling are `MIT OR GPL-2.0-only`;
   ns-3 modules, the site, docs and data are `GPL-2.0-only`. Every original
   `.h`/`.hpp`/`.cc`/`.cpp`/`.go`/`.py`/`.sh` starts with
   `// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)` +
   `// SPDX-License-Identifier: <MIT OR GPL-2.0-only | GPL-2.0-only>` (`#`
   comments where needed), matching its directory in `LICENSING.md`; an
   outside contributor may add their own `Copyright (c) <year> <Name>` line
   beneath the org line, never replace it, and signs off every commit (DCO,
   CONTRIBUTING "Outside contributions"). CI (`reusable-licence-check.yml`)
   checks the SPDX line, and the org line's place when a header names more
   than one holder; a header with a single, other holder (a replaced org line,
   or third-party code) passes it, so review catches that. A new directory
   gets its row in `LICENSING.md` in the same PR.
2. **The licence boundary only goes one way.** GPL code may use the dual
   parts; dual code never pulls GPL-only code in: a `core/` file includes only
   the C++ standard library, other `core/` files and the dual-licensed `core/`
   of a dependency pinned by commit and declared as the `core-deps` input of
   every workflow that runs the licence check (one calling
   `reusable-licence-check.yml`, or one calling `reusable-ns3-ci.yml`, which
   forwards it; workflow file names differ per repo), each with the same pin,
   with `core-roots` naming the repo's own `core/`
   (without it the check skips core includes; a protocol's `core/` on
   swarm-core's; CI checks it, `check-headers --core-dep`), and a dual script imports no GPL-only code. Code coming from AntHocNet keeps its
   licence: its `core/`/`tools/` (dual) may land in dual or GPL paths here; its
   `ns3/` modules and `web/` (GPL-2.0-only) only in GPL paths. Third-party code
   (AntHocNet's vendored `aomdv`/`gpsr`, IITP RAS) lands only in GPL paths with
   its provenance recorded. Write clean implementations against public ns-3
   interfaces rather than copying ns-3's `src/aodv`/`src/olsr`.
3. **Wire formats are POD + versioned.** Control headers are
   simulator-independent POD structs with bounds-checked little-endian
   readers/writers, a leading version byte, and deterministic roundtrip + fuzz
   tests. Changing a field or its units bumps the version byte.
4. **No contrib module named `core`** (collides with ns-3's `src/core`). The
   shared module is `swarm-core` (`#include "ns3/swarm-core-module.h"`), and
   every protocol builds on it, AntHocNet included: `core/` on its `core/`, the
   ns-3 adapter on `SwarmRoutingBase` (swarm-routing/swarm-adapter-ns3#14).
5. **Determinism.** A fixed `--seed=<N>` gives byte-identical output. All
   randomness through the simulator's seeded streams or an injected RNG port;
   never libc `rand()`, wall-clock time, or unordered-container iteration order
   in anything that reaches an output.
6. **Comparisons are paired.** Per-seed deltas across >= 20 seeds, emitting the
   canonical `##CONFIG##`, `##RUN##`, `##BENCH##`, `##DIAG##` lines. A
   comparator arm (a protocol we did not design) counts only after its three
   gates: a fidelity sheet from its paper, the per-PR delivery smoke, and an
   anchor reproducing the paper's own trend. Non-paper mechanisms ship
   default-off (CONTRIBUTING invariant 9).
7. **Keep bounded structures bounded** (visited paths, dedup histories, queues
   carry a configured cap).
8. **CI hygiene.** Actions pinned by full commit SHA with a `# vX.Y.Z` comment;
   buildx caches scoped per profile; transient artifacts `retention-days` <= 7.
   Every job that runs steps has a `timeout-minutes` cap (a job that only
   calls a reusable workflow cannot take one: the called workflow's jobs carry it), and every apt, npm or installer step
   its own, sized from recent green runs; `apt-get update` runs with
   `--error-on=any` inside a shell retry. Ubuntu mirror outages are the usual
   cause of a red run.
9. **Nothing shipped depends on `.claude/`.** Skills hold procedures; scripts
   that anything shipped needs live in `tools/` (AntHocNet ADR-0014).
<!-- org-sync:end org-rules -->
10. **Fidelity sheet before code.** No protocol code lands in `core/` or `ns3/` until `docs/fidelity.md` has been reviewed (by the maintainer; for a v0 sheet, as below). Every mechanism and parameter cites its paper section ([SUF12], the version this repository implements; [SF07] for deviations), or is marked `repo choice: <reason>` or `unknown`. While the papers are closed and unread, rows come from public sources ([maintainer, 2026-11-24](https://github.com/swarm-routing/.github/issues/881#issuecomment-7147077907); org ROADMAP "Public-source v0 protocols"): each cites its bib entry and page, is marked `secondary: [KEY]` (or `repo choice` when its description has no bibliographic record), and the sheet and the code built on it are v0. For such a v0 sheet, CodeRabbit's review plus green required checks count as the review (maintainer decision 2026-11-24, recorded on swarm-routing/.github#881 and quoted on #46); the maintainer's own review follows once the papers are in hand, and gates the anchor and any claim of paper fidelity. Never a value from memory or from another protocol.
11. **`core/` never includes a simulator header.** It includes only the C++ standard library, its own files and swarm-core's dual-licensed `core/` (through its vcpkg port, at the release `swarm-core.lock` names); the energy it scores comes in through swarm-core's energy port (`IEnergy`, `swarm-ports.h`). The ns-3 adapter only converts headers, executes `RouteDecision`s and owns timers/queues (AntHocNet golden rules 1–2).
12. **Written fresh; BeeAdHoc is a sibling, not a source.** No AntHocNet arm exists for BeeSensor, so `core/` (dual) is original work. BeeSensor descends from BeeAdHoc (swarm-routing/BeeAdHoc): reusing a BeeAdHoc pattern means citing [SUF12] for it in the fidelity sheet, and code copied from BeeAdHoc keeps BeeAdHoc's licence and provenance. Paper copies stay in a private paper store the maintainer keeps, never in this public repository: cite by DOI link.
13. **The scenario is the WSN convergecast family.** Benchmarks run sim-tools' many-to-one WSN convergecast family (swarm-routing/sim-tools#55; battery through ns-3's `EnergySource` and swarm-core's energy port), never the ruled-out sub-GHz duty-cycled mesh (swarm-routing/AntHocNet#858); a family changes the scenario, never this protocol's defaults (AntHocNet ADR-0019).

## Conventions

<!-- org-sync:begin conventions -->
- Issues follow the org taxonomy ([CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md#issues), from
  [AntHocNet ADR-0013](https://github.com/swarm-routing/AntHocNet/blob/main/docs/adr/0013-track-bugs-and-findings-as-issues.md)): one type label
  (`bug`/`enhancement`/`chore`/`documentation`/`verification`, plus `epic` for
  umbrellas), area label(s) (`protocol`/`adapter`/`ns3`/`benchmark`/
  `observability`/`packaging`/`ci`/`learn-site`/`literature`), one `model:*`
  suggestion (a model on the Claude Pro plan), one `priority:P1|P2|P3` on
  non-epic issues (none on an epic), and a `release:vX.Y.Z` label only when
  a release in the repository's ladder (`docs/roadmap.md`, else the org
  ROADMAP's release train) gates the issue: that label set is the version's
  scope, released when its issues are done (CONTRIBUTING "Cutting a
  release"). Labels come from `.github`'s `labels.json`, applied to every
  repository as soon as it changes (never deleting one); a release version
  it lacks is added there (and to CONTRIBUTING's label table), or, in a
  repository that keeps its own release labels (AntHocNet), created with
  `gh label create release:vX.Y.Z`.
- Issue bodies: **Context** (evidence, numbers, links) · **Scope** ·
  **Acceptance criteria** (checkboxes) · **Depends on** (cross-repo form
  `swarm-routing/<repo>#N`) · **References**. Children of an epic say "Part of
  #N" and are linked as sub-issues. Comments you post end with the Claude Code
  footer.
- Issues migrated from AntHocNet carry `migrated` and start with *Migrated from
  `danieljoppi/AntHocNet#N`*.
- Epics are listed in a public repository's README `## Epics` and the org
  [ROADMAP](https://github.com/swarm-routing/.github/blob/main/ROADMAP.md#epics),
  generated from the `epic` issues by `.github`'s `tools/epics/epics.py`. An
  open epic is Planned (no sub-issue closed) or In progress (some closed); it
  is Done or Dropped only once the epic itself is closed (completed or not
  planned). The lists follow the issues with no hand step: an issue change
  that can move them makes the org-managed `epics-changed.yml` run org-bot's
  `epics` task, which opens the refresh PRs. Never edit a generated section
  by hand; private repositories keep none.
<!-- org-sync:end conventions -->

## Git workflow

<!-- org-sync:begin git-workflow -->
- Branch from `main` (`claude/<short-topic>`), one focused change per PR.
- **Always open a PR to `main`** once the branch is pushed — every change is
  tracked through one.
- **PRs are squash-merged** (the only merge method enabled). The PR title is
  the commit on `main`: a lowercase Conventional Commit, `type(scope)!:
  subject`, type one of `feat fix docs style refactor perf test build ci
  chore revert`, subject starting lowercase.
- Push with `git push -u origin <branch>`; merge when CI is green.
- **`main` takes no direct push**, in any repo: its ruleset requires a PR and
  the required checks, not an up-to-date branch. Bots push `bot/<name>`
  branches and open PRs; a release is the bump PR from `bot/release`, tagged
  after it merges (CONTRIBUTING "Cutting a release").
- A PR behind `main` may merge as it is. Update it
  (`gh api -X PUT "repos/<owner>/<repo>/pulls/<n>/update-branch"`, the PR's
  base repository) only when `main` changed what it touches (a template, a
  workflow, a required check), then merge after its CI. Never update a
  merge-queue PR by hand: enable auto-merge and the queue tests it on the
  latest `main` (CONTRIBUTING "Merge when CI is green"). Never force-push a
  branch someone else pushed. A behind `bot/release` PR: dispatch the release
  `bump` again.
- **Settings are code.** Settings, rulesets, required checks and the Actions
  allowlist change only by a PR to the repo's `[settings]` in
  `.github/org-sync.toml` or to `templates/rulesets/` in
  `swarm-routing/.github`, never in the UI or by a direct API write. A
  rulesets change applies on merge, a `[settings]` change on its push through
  the org-managed `settings-apply.yml` (swarm-routing/.github#569). A required
  check runs on every PR (no `paths:` filter; skip work inside a gate job) and
  is named exactly as its check run. A new third-party action goes into
  `defaults.json` `selected_actions` (`templates/rulesets/`) in swarm-routing/.github
  before or with the workflow that uses it, or `repo-settings` refuses the repo.
<!-- org-sync:end git-workflow -->

<!-- org-sync:begin skills -->
## Agent skills

The org's procedures ship as the Claude Code plugin **`swarm-routing`**
([`swarm-routing/skills`](https://github.com/swarm-routing/skills)), which this
repository's `.claude/settings.json` enables; other agents install the same
skills with `npx skills add swarm-routing/skills` ([skills.sh](https://skills.sh)).
A skill is the procedure; its script does the work without it (golden rule 9),
so an agent without the skill starts from the script. Plugin missing? Run
`claude plugin marketplace update swarm-routing` and start a new session.

| Task | Script (any agent; in `swarm-routing/.github` unless named) | Skill |
|---|---|---|
| Bring a repository onto the org templates, or fix drift | `tools/org-sync/org_sync.py` | `org-repo` |
| Write or review a protocol's paper-fidelity sheet (`docs/fidelity.md`) | `tools/fidelity/fidelity.py` | `fidelity-sheet` |
| Check a diff against the org golden rules before a PR or review | `tools/protocol-review/check_invariants.py` | `protocol-review` |
| Bring the README, AGENTS/CLAUDE/CONTEXT and docs/ to the org standard | `tools/docs-review/check_docs.py` | `docs-review` |
| Find new papers on a topic, or confirm a reference (free sources only) | `tools/lit-search/lit_search.py` | `lit-search` |
| Write or review docs/references.bib (every paper and org release relied on, confirmed from its record) | `tools/fidelity/fidelity.py` (bib), `tools/zenodo/zenodo.py` | `references` |
| Take open pull requests from review to merge | `tools/pr-status/pr_status.py` | `pr-shepherd` |
| Measure what the agent files cost a session, or where its tokens went | `swarm-routing/skills` `tools/token-audit/token_audit.py` | `token-audit` |
| Register for the OpenSSF Best Practices badge, or check the answers | `cmd/bestpractices` (Go) | `bestpractices` |
| Check or bump the release a repository builds on (`swarm-core.lock`, `ns3-tools.lock`) | `tools/checks/release_lock.py`, `tools/checks/check-swarm-core-pin.py` | `dependency-bump` |
| Repair or add a port of the org's vcpkg registry | `swarm-routing/vcpkg-registry` `tools/port_bump.py` | `vcpkg-port` |
| Cut a release on the maintainer's request, and its aftercare | `tools/release/release_check.py`, `tools/zenodo/zenodo.py` | `release` |
| Run a benchmark campaign from a plan | `swarm-routing/sim-tools` `python/ns3_tool/campaign.py` | `ns3-campaign` |
| Record a reviewed SonarQube Cloud false positive or accepted finding | `tools/sonar-triage/sonar_triage.py` | `sonar-triage` |
| Coordinate workers across repositories (tickets, PRs, handoffs) | `tools/issues/handoff.py`, `tools/status/status.py`, `tools/issues/criteria.py` | `orchestrate` |

A skill only this repository uses lives in its own `.claude/skills/`; one two
repositories need moves to the plugin. Skills that file, cite and extract
papers stay in the maintainer's private library; a public skill may point to
them, never carry their content.
<!-- org-sync:end skills -->

<!-- org-sync:begin agent-defaults -->
## Working defaults

Condensed from [andrej-karpathy-skills](https://github.com/forrestchang/andrej-karpathy-skills).

- **Assumptions:** state the ones that matter. Ask only when the choice
  belongs to the maintainer (a default, a published number, a cell, the
  scope), with your recommendation and its reason, never the options alone.
  Otherwise pick the sensible option, say which, and keep going: long
  unattended runs, like campaigns, depend on that.
- **Simplicity:** the least code that solves the task. No speculative
  features, configurability or abstractions for one use.
- **Surgical diffs:** every changed line traces to the request. Match the
  surrounding style. Mention unrelated dead code rather than deleting it, and
  remove only the orphans your own change created. Update the doc or ADR of a
  documented decision you change.
- **Verifiable goals:** a bug gets a reproducing test first; a refactor passes
  before and after. Finish when the check passes, not when the code looks right.

## Session habits

- **Handoffs are always a ticket**: work in flight at a session's end, or a
  handoff asked for, is an issue from the *Handoff* template (label
  `handoff`), never a file in the repo; a session continuing a handoff
  updates that issue. Continued work starts from the newest open `handoff`
  issue for it, a new task from the request; close the issue, and any older
  one it superseded, when its work is done ([AntHocNet ADR-0013](https://github.com/swarm-routing/AntHocNet/blob/main/docs/adr/0013-track-bugs-and-findings-as-issues.md) item 5).
- **Attach only the repositories the task needs**: every request loads each
  attached repository's agent files.
- **Start from the record, not from memory:** the matching `handoff` issue,
  then the issue's acceptance criteria, then `main`. Check a claim against its
  source before it goes into an issue or a PR.
- **Script what repeats**: a check or lookup run more than a few times
  becomes a script in `tools/` that prints a summary; read the verdict, not
  the raw data (AntHocNet ADR-0014).
- **Automate what can be automated** (org CONTRIBUTING invariant 8): a step
  stays manual only when no API or permission exists for it, or the
  maintainer reserves the decision; list it in swarm-routing/.github#568.
- **Measure before cutting or adding agent text** with the `token-audit`
  skill (`swarm-routing/skills` `tools/token-audit/token_audit.py`). MCP
  servers, plugins, token habits and the long form of each pitfall below:
  [`docs/agents.md`](https://github.com/swarm-routing/.github/blob/main/docs/agents.md)
  in swarm-routing/.github (ADR-0005).

## Response style — caveman (token economy)

Answer in tight, low-filler prose: no hedging, pleasantries or preamble; same
information, fewer output tokens. **The record stays full:** code, commands,
paths, error text and benchmark numbers byte-for-byte, and commit messages,
PR bodies, ADRs, `docs/` and issue threads detailed (AntHocNet's AC_BE_NQOS /
A2 investigation was recoverable only from thorough threads). Caveman the
chat, not the record.

## Agent pitfalls

- **Before every push, run `make check`** (none: the "Build & verify"
  commands; `make pre-push TITLE='…'` where it exists) **and check the PR
  title** (Git workflow): a skipped step costs a CI round
  (swarm-routing/.github#586).
- `gh api … -F body=@file` reads the file; `-f body=@file` posts the literal
  text `@file`.
- When the permission system refuses a command (a merge, say), stop and report
  it. Never retry it another way, and never ask another agent to run it.
- Edit files with the editor tools, never a shell heredoc or `sed -i`, and
  touch one repository per command (swarm-routing/.github#578).
- Stage files by name, never `git add -A`; keep build output in `.gitignore`
  (swarm-routing/.github#644).
- A Go test reads only files under `cmd/` or `internal/` (`testdata/`)
  (swarm-routing/.github#587).
- Clean up only your own directory, never a shared one
  (swarm-routing/.github#644).
- Search an output the harness saved to a file (`grep`, `head`, `sed -n`),
  never read it whole; wait on a PR with `pr_status.py wait` or `wait
  --merged`, not by subscribing to its activity (swarm-routing/.github#794).
- A PR body's `Closes #N` closes the issue on merge; write `Part of #N` while
  acceptance criteria remain open.
- Before saying a tool or check is missing, look at `main` (`git fetch`,
  `origin/main`), not a stale local checkout.
- Write another repository's issue in full, `swarm-routing/<repo>#N`, also in
  a list or range: a bare `#N` links to the repository the text is in
  (swarm-routing/.github#277). An ns-3 item is its GitLab URL (or link text
  `nsnam/ns-3-dev#N`); text bound for ns-3's GitLab names ours by full GitHub
  URL (CONTRIBUTING "ns-3 bugs (RCAPA)").
- An issue called done in `ROADMAP.md` or an AGENTS.md is not evidence: read
  its acceptance criteria (swarm-routing/.github#274).
- Change text inside `org-sync:begin/end` markers only through
  `swarm-routing/.github` `templates/`, then org-bot's refresh PRs; never add
  such commits to an unrelated PR (swarm-routing/.github#236).
- With a merge queue, merge by enabling auto-merge (squash); a direct merge is
  refused (HTTP 405). Only the required checks (`rules/branches/main`) gate
  a merge; a report-only check (`codecov/patch`, Sonar) is triaged, not
  waited on. Merge an outside contributor's PR only after `dco` passed on its
  head, and never push to it (swarm-routing/.github#288; CONTRIBUTING "Merge
  when CI is green").
- `review / coderabbit` is required (swarm-routing/.github#294), so
  auto-merge may go on at once (outsiders: after `dco`); verify, fix or
  answer each thread, then resolve (CONTRIBUTING "AI review
  findings"). Thread-free: `pulls/N/comments` and the reviews show none.
  Where not required, wait with `pr_status.py gate REPO#N`
  (swarm-routing/.github#238).
- Never add a `Signed-off-by` trailer, for the maintainer or anyone else.
- Never delete a stale branch or ask the maintainer to: org-bot's daily
  `branch-sweep` does (swarm-routing/.github#595).
- Releases are cut on request only, once the version's `release:vX.Y.Z`
  issues and its ladder exit criteria are done; never approve a gated publish;
  recover a failed publish with "Re-run all jobs"; read a DOI from Zenodo,
  never type it; never dispatch the site's `release-sync.yml` by hand
  (swarm-routing/.github#571).
- Cite a paper by its `https://doi.org/<DOI>` link, read from its record
  (`lit-search`), or a DOI-less work by its publisher's page; never point into
  or name the private paper library.
- Never dismiss a security alert or handle a leaked secret: both are the
  maintainer's; review `security-autofix.yml`'s PRs like any other
  (swarm-routing/.github#629).
- A suspected bug gets its RCAPA ticket before any investigation, pausing
  other work: ns-3 in swarm-routing/sim-tools, a published-library
  regression in its repository. Open it with swarm-routing/.github
  `tools/rcapa/rcapa.py open` (the API sets no form labels), log each step
  (`rcapa.py log`). Workarounds link the ID; upstream reports go only through
  swarm-routing/ns3-upstream-report; `git tag --contains` decides, never
  memory (CONTRIBUTING "RCAPA"; swarm-routing/.github#952).
- Coordination (swarm-routing/.github#1140): tags by `campaign-tag.yml`
  (maintainer; orchestrator: reviewed frozen plans), no REST `git/refs`
  write (use `git push`); say "needs <repo>" first; reply to `@parent`;
  tick boxes, then close; a post-merge review: a normal "do not merge" PR.
<!-- org-sync:end agent-defaults -->

## Where to look

| You want to… | Go to |
|--------------|-------|
| The org's invariants, labels, issue shape | [`swarm-routing/.github` CONTRIBUTING.md](https://github.com/swarm-routing/.github/blob/main/CONTRIBUTING.md) |
| Record an architecture decision | [`docs/adr/`](docs/adr/) (`0000-template.md`) |
| Know which release a piece of work serves, or why something is not planned | [`docs/roadmap.md`](docs/roadmap.md): the release ladder v0.1.0 → v1.0.0, exit criteria, non-goals; issues carry `release:` labels |
| What the paper specifies, and where this implementation departs from it | [`docs/fidelity.md`](docs/fidelity.md), its sources in [`docs/references.bib`](docs/references.bib) |
| The sibling protocol BeeSensor descends from | [`swarm-routing/BeeAdHoc`](https://github.com/swarm-routing/BeeAdHoc) (`docs/fidelity.md`, `core/`) |
| Shared primitives (energy port, router observer, wire readers) | [`swarm-routing/swarm-core`](https://github.com/swarm-routing/swarm-core), consumed by release (`swarm-core.lock`, its vcpkg port) |
| The benchmark scenario family | swarm-routing/sim-tools#55 (many-to-one WSN convergecast) |
| Pick up open work | this repo's issues — highest open `priority:P*` first; newest open `handoff` issue for work in flight |
