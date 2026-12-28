# CONTEXT.md — orientation and history

Background an agent or a new contributor needs that does not belong in
`AGENTS.md`: domain notes, current state, glossary, open questions. Read the
section a task needs, not the whole file.

## Current state

**Status: v0 fidelity sheet and `core/` v0.** The repository carries the
org templates, the release ladder ([`docs/roadmap.md`](docs/roadmap.md)),
the release workflow, the fidelity sheet
([`docs/fidelity.md`](docs/fidelity.md)), and `core/` v0 (package
`beesensor-core`): wire format, router and tests. Epic #3 was deferred on 2026-11-22
(decision 23 on swarm-routing/.github#672); the maintainer lifted that
deferral for setup and a building, tested skeleton on 2026-11-24
(https://github.com/swarm-routing/.github/issues/881#issuecomment-7147054971).
The same day the maintainer decided that a protocol without an open paper is
built first from public sources
(https://github.com/swarm-routing/.github/issues/881#issuecomment-7147077907;
both are in the org ROADMAP, decision 23 as amended). BeeSensor's sheet is
therefore a v0 from open secondary descriptions, and `core/` v0 is built on
it (#40). For such a sheet, CodeRabbit's review plus green required checks
count as the review (maintainer, 2026-11-24, swarm-routing/.github#881, quoted
on #46). The maintainer's own review follows once the papers are in hand. The
anchor gate stays open. [SUF12] has since been read in full (#120), and v0.1.0
was released on 2026-12-04 on the maintainer's word (#113).

History of the scope: swarm-routing/.github#54 first listed BeeSensor as out
of scope, as part of the ruled-out low-power duty-cycled radio family
(swarm-routing/AntHocNet#858). The maintainer reversed this on 2026-11-22
(item 10 on swarm-routing/.github#672, recorded on swarm-routing/.github#54
and swarm-routing/.github#275): BeeSensor is in scope with a many-to-one WSN
convergecast family in sim-tools' catalogue (swarm-routing/sim-tools#55),
which is not the sub-GHz duty-cycled mesh. M-IAR
(https://doi.org/10.1109/imtc.2008.4547341), once merged with BeeSensor in a
review, is a different work.

## Relation to BeeAdHoc

BeeSensor is by the same group (Farooq) as BeeHive and BeeAdHoc
(swarm-routing/BeeAdHoc) and carries the bee metaphor (scouts, foragers,
a hive at each node) from MANET routing to sensor networks. Where BeeAdHoc
routes any-to-any between mobile nodes, BeeSensor routes many-to-one from
sensors to a sink and weighs the nodes' remaining energy. What it takes from
BeeAdHoc, and what it changes, is read from the papers into
`docs/fidelity.md`; this section is the lineage only, not a
specification (golden rule 12).

## Glossary

- **Convergecast:** many-to-one traffic from every sensor to one sink.
- **Sink:** the node that collects the sensors' data.
- **[SUF12], [SF07]:** the two BeeSensor papers (`docs/references.bib`):
  the 2012 journal version, which this repository implements, and the 2007
  workshop paper.

## Open questions

- [SF07]'s text: closed-access (OpenAlex, 2026-11-24) and still unread.
  Reading it is a maintainer step (#25); what it would add to
  `docs/fidelity.md` is listed there under "Differences between [SF07] and
  [SUF12]".
- Whether a swarm-core energy port release carries what BeeSensor scores
  (swarm-routing/swarm-core#10).
