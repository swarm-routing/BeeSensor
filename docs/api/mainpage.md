# BeeSensor class documentation

BeeSensor (Saleem, Ullah & Farooq, [Information Sciences 200, 2012](https://doi.org/10.1016/j.ins.2012.02.024)) is a honeybee-inspired, energy-aware routing protocol for wireless sensor networks: many-to-one convergecast to a sink, scored through swarm-core's energy port (`IEnergy`).

**Status: v0 from public secondary sources.** Both BeeSensor papers are closed-access, so the fidelity sheet and the `core/` built on it come from public secondary sources. No claim of paper fidelity is made, and there is no release yet.

This reference covers `core/`, the simulator-agnostic C++ library (CMake package `beesensor-core`, imported target `beesensor::core`): the v0 constants, the versioned wire headers and the per-node router. An ns-3 module is planned and not documented here.

- [Install guide](https://github.com/swarm-routing/BeeSensor/blob/main/docs/install.md)
- [Paper-fidelity sheet](https://github.com/swarm-routing/BeeSensor/blob/main/docs/fidelity.md)
- [Release ladder](https://github.com/swarm-routing/BeeSensor/blob/main/docs/roadmap.md)
- [Licensing](https://github.com/swarm-routing/BeeSensor/blob/main/LICENSING.md)
- [Repository README](https://github.com/swarm-routing/BeeSensor/blob/main/README.md)
