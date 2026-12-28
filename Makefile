# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: GPL-2.0-only
#
# BeeSensor: the org's standard targets (swarm-routing/.github#11). Every org
# repo has these same target names, with this repo's own commands behind them;
# `org-sync check` verifies the names are present, never the recipes. Add
# repo-only targets above the org-tools block at the end: that block is the
# org's, refreshed by org-bot (swarm-routing/.github#615). `make help` lists
# everything with a `## ` note.

NS3_IMAGE ?= ghcr.io/swarm-routing/ns3-dev:latest-debug
PLATFORM  ?=
# container kind: the image's Dockerfile and its build arguments
DOCKERFILE ?= Dockerfile
BUILD_ARGS ?=
# swarm-core's core/ at the release swarm-core.lock names (its tag): the include
# check's dependency, and core-test's swarm-core when no vcpkg is given.
SWARM_CORE_SRC ?= $(HOME)/.cache/swarm-routing/swarm-core
SWARM_CORE_REF ?= v2.3.0
# The ns-3 module swarm-core: swarm-routing/swarm-adapter-ns3 at the tag ns3.yml's
# `dependencies:` pins (read from it, so the two never drift).
SWARM_ADAPTER_REF ?= $(shell sed -nE 's#^[[:space:]]*swarm-core=swarm-routing/swarm-adapter-ns3@(v[^[:space:]]+)[[:space:]]*$$#\1#p' .github/workflows/ns3.yml | head -1)
# A checkout of it for the ns-3 build: cloned at SWARM_ADAPTER_REF when missing; point it
# at another checkout to build on that (a warning says when it is not at the tag).
SWARM_ADAPTER_NS3 ?= $(abspath $(CURDIR)/../swarm-adapter-ns3)
NS3_RUN = docker run --rm -v "$(CURDIR):/src/beesensor:ro" -v "$(SWARM_ADAPTER_NS3):/src/swarm-adapter-ns3:ro" $(NS3_IMAGE) \
	ns3-build-contrib --strict-warnings --quality-modules beesensor

.DEFAULT_GOAL := help
.PHONY: help build test lint format check clean shell ci headers core-test swarm-core swarm-adapter

help: ## list the targets
	@awk 'BEGIN{FS=":.*## "} /^[a-zA-Z0-9_-]+:.*## /{printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)

build: swarm-adapter ## build what this repo ships: the ns-3 module beesensor (ns3/, with core/)
	$(NS3_RUN) swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3

test: core-test swarm-adapter ## the fast tests CI runs on every PR: core/ alone, then the beesensor suite
	$(NS3_RUN) --test swarm-core=/src/swarm-adapter-ns3 beesensor=/src/beesensor/ns3

swarm-adapter:  # swarm-adapter-ns3 at SWARM_ADAPTER_REF in SWARM_ADAPTER_NS3, for the ns-3 build
	@[ -e "$(SWARM_ADAPTER_NS3)" ] || { [ -n "$(SWARM_ADAPTER_REF)" ] || { echo "make: no swarm-adapter-ns3 tag in .github/workflows/ns3.yml dependencies: (pass SWARM_ADAPTER_REF=<tag> or SWARM_ADAPTER_NS3=<checkout>)" >&2; exit 2; }; \
	  git -c advice.detachedHead=false clone -q --depth 1 --branch "$(SWARM_ADAPTER_REF)" https://github.com/swarm-routing/swarm-adapter-ns3 "$(SWARM_ADAPTER_NS3)"; }
	@tag=$$(git -C "$(SWARM_ADAPTER_NS3)" rev-parse -q --verify "refs/tags/$(SWARM_ADAPTER_REF)^{commit}" 2>/dev/null); \
	  [ -n "$$tag" ] && [ "$$tag" = "$$(git -C "$(SWARM_ADAPTER_NS3)" rev-parse HEAD 2>/dev/null)" ] || \
	  echo "make: $(SWARM_ADAPTER_NS3) is not at swarm-adapter-ns3 $(SWARM_ADAPTER_REF), the tag CI builds on" >&2

# The org .clang-format unless this repo ships its own, as CI's format check.
CLANG_STYLE = $(if $(wildcard .clang-format),file,file:$(ORG_DIR)/.clang-format)

lint: org-tools ## static checks, no changes
	git ls-files "*.h" "*.cc" "*.cpp" "*.hpp" | xargs -r clang-format-18 --style="$(CLANG_STYLE)" --dry-run --Werror

format: org-tools ## apply the formatters
	git ls-files "*.h" "*.cc" "*.cpp" "*.hpp" | xargs -r clang-format-18 --style="$(CLANG_STYLE)" -i

clean: ## remove build outputs
	rm -rf build dist

shell: ## an interactive shell in the dev image with this repo at /src
	@command -v docker >/dev/null || { echo "make shell: docker not found (Docker Desktop, Colima, or docker.io)" >&2; exit 127; }
	docker run --rm -it -v "$(CURDIR):/src" -w /src $(if $(PLATFORM),--platform $(PLATFORM)) $(NS3_IMAGE) bash

swarm-core:  # swarm-core at SWARM_CORE_REF (swarm-core.lock's tag)
	@[ -d "$(SWARM_CORE_SRC)/.git" ] || git init -q "$(SWARM_CORE_SRC)"
	@git -C "$(SWARM_CORE_SRC)" fetch -q --depth 1 https://github.com/swarm-routing/swarm-core $(SWARM_CORE_REF) && git -C "$(SWARM_CORE_SRC)" checkout -q --detach FETCH_HEAD

headers: org-tools swarm-core ## licence headers (org rule 1): the Go gate CI runs, in docker or built with go
	"$(ORG_DIR)/tools/checks/check-headers.sh" --dual core/ --core core/ --core-dep "$(SWARM_CORE_SRC)/core" .

check: lint test headers org-sync-check ## everything CI gates on

ci: check ## exactly what CI runs

# The release asset for swarm-routing/.github's reusable-release.yml, which sets
# RELEASE_VERSION (locally: .cz.toml's version). A git archive of the commit, so
# only tracked files, deterministically: beesensor-<ver>/ with core/ (once it
# exists, with its LICENSE), docs/, the licence files, README.md, AGENTS.md,
# CITATION.cff, the Makefile and CHANGELOG.md (once the first bump writes it).
RELEASE_VERSION ?= $(shell sed -n 's/^version = "\(.*\)"$$/\1/p' .cz.toml)
.PHONY: dist
dist: ## the release asset in dist/: beesensor-<ver>.tar.gz
	rm -rf dist && mkdir -p dist
	git archive --format=tar.gz --prefix=beesensor-$(RELEASE_VERSION)/ -o dist/beesensor-$(RELEASE_VERSION).tar.gz HEAD \
		$$(git ls-tree --name-only HEAD core docs LICENSE LICENSE-MIT LICENSING.md README.md AGENTS.md CITATION.cff Makefile CHANGELOG.md)
	if git ls-tree --name-only HEAD core | grep -q .; then \
		tar -tzf dist/beesensor-$(RELEASE_VERSION).tar.gz | grep -qx 'beesensor-$(RELEASE_VERSION)/core/LICENSE'; fi

# core/ takes swarm-core from its vcpkg port (vcpkg.json, vcpkg-configuration.json)
# when VCPKG_ROOT names a vcpkg checkout, as CI does; otherwise from
# SWARM_CORE_DIR, by default the released checkout `make swarm-core` fetches.
VCPKG_ROOT ?=
SWARM_CORE_DIR ?= $(if $(VCPKG_ROOT),,$(SWARM_CORE_SRC)/core)
# one build directory per source: CMake reads the vcpkg toolchain only on a
# directory's first configure, so the two never share one
CORE_BUILD = build/core$(if $(VCPKG_ROOT),,-local)
core-test: $(if $(VCPKG_ROOT),,swarm-core) ## core/ alone, no ns-3: CMake + ctest with CI's strict warnings
	cmake -S core -B $(CORE_BUILD) $(if $(VCPKG_ROOT),-DSWARM_CORE_DIR= -DCMAKE_TOOLCHAIN_FILE=$(VCPKG_ROOT)/scripts/buildsystems/vcpkg.cmake,-DSWARM_CORE_DIR=$(SWARM_CORE_DIR)) \
		&& cmake --build $(CORE_BUILD) && ctest --test-dir $(CORE_BUILD) --output-on-failure --no-tests=error

# org-sync:begin org-tools
# The org tooling (check-headers, org-sync): a shallow clone, refreshed to ORG_REF,
# by default the template commit .github/org-sync.lock pins, as CI checks (#586).
ORG_DIR   ?= $(HOME)/.cache/swarm-routing/dotgithub
ORG_REF   ?= $(or $(shell sed -nE 's/^commit = "([0-9a-f]{40})"[[:space:]]*$$/\1/p' .github/org-sync.lock 2>/dev/null),main)
# make pre-push TITLE='type(scope): subject': the PR title rule of reusable-pr-title.yml
export TITLE
TITLE_RE  := ^(feat|fix|docs|style|refactor|perf|test|build|ci|chore|revert)(\([a-z0-9._/-]+\))?!?: [^A-Z ](.*[^ ])?$$

.PHONY: org-tools org-sync-check pre-push

org-tools:  # the same templates CI checks against: refreshed to ORG_REF every time
	@[ -d "$(ORG_DIR)/.git" ] || { git init -q "$(ORG_DIR)" && git -C "$(ORG_DIR)" remote add origin https://github.com/swarm-routing/.github; }
	@git -C "$(ORG_DIR)" fetch -q --depth 1 origin $(ORG_REF) && git -C "$(ORG_DIR)" checkout -q --detach FETCH_HEAD

org-sync-check: org-tools ## org-managed files match the org templates
	python3 -I "$(ORG_DIR)/tools/org-sync/org_sync.py" check .

pre-push: check ## before every push: make check, then TITLE='type(scope): subject' (the PR title)
	@[ -n "$$TITLE" ] || { echo "make pre-push: pass TITLE='<the PR title>'" >&2; exit 2; }
	@printf '%s\n' "$$TITLE" | grep -Eq '$(TITLE_RE)' || { echo "PR title is not a lowercase Conventional Commit: $$TITLE" >&2; exit 1; }
	@echo "pre-push: ok ($$TITLE)"

.PHONY: doctor
doctor: ## this machine's tools against the versions CI runs (the org's tools/versions.env, go.mod), and the hosts the network steps need
	@$(MAKE) -s org-tools || echo "doctor: could not refresh $(ORG_DIR) (offline?): using it as it is" >&2
	@"$(ORG_DIR)/tools/doctor/doctor.sh" .

# ruff as reusable-python-ci.yml runs it (#997): the repository's own ruff config,
# else the org ruff.toml (from ORG_DIR); `ruff-setup` refreshes ORG_DIR and warns
# when the local ruff is not the org's RUFF_VERSION (tools/versions.env)
RUFF_CONFIG = $(if $(wildcard ruff.toml .ruff.toml)$(shell grep -qs '^\[tool\.ruff' pyproject.toml && echo own),,--config "$(ORG_DIR)/ruff.toml")
.PHONY: ruff-setup
ruff-setup:
	@$(MAKE) -s org-tools || echo "ruff-setup: could not refresh $(ORG_DIR) (offline?): using it as it is" >&2
	@want=$$(sed -n 's/^RUFF_VERSION=//p' "$(ORG_DIR)/tools/versions.env"); have=$$(ruff --version 2>/dev/null | cut -d' ' -f2); \
	  [ "$$have" = "$$want" ] || echo "ruff-setup: ruff $${have:-not found}, CI runs $$want: pip install ruff==$$want" >&2
# org-sync:end org-tools
