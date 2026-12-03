// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// BeeSensor as an arm of swarm-routing/sim-tools' comparison harness
// (routing-bench): compiled only when routing-bench is installed beside this
// module (CMakeLists.txt). routing-compare finds this file and calls
// RegisterArms_beesensor() at start-up; the arm's name is `beesensor`.
//
// BeeSensor is many-to-one: every event goes to a sink. The arm runs only in
// the harness's converge mode (--sink=N, every flow to node N; golden rule
// 13, the WSN convergecast family, swarm-routing/sim-tools#55), and makes that
// node BeeSensor's sink. A run without --sink is refused (Validate).
#include "ns3/abort.h"
#include "ns3/beesensor-helper.h"
#include "ns3/beesensor-routing-protocol.h"
#include "ns3/boolean.h"
#include "ns3/global-value.h"
#include "ns3/routing-bench-arm.h"

#include <cmath>
#include <cstdint>
#include <string>

namespace ns3 {
namespace beesensor {
namespace {

/// The run's sink, from Configure. The harness makes a new arm for each of
/// Configure, Validate and the runs (bench::Registry().Make), so what
/// Configure reads is kept for the process, as other arms keep theirs in
/// attribute defaults; every run of one process shares its command line.
int64_t g_sink = -1;

/// The value of the harness's `sink` option, or -1. ns-3's CommandLine reads
/// `--sink=N` and `-sink=N` alike, the last one given winning; so does this.
int64_t SinkArgument(const std::vector<std::string>& args) {
    int64_t sink = -1;
    for (const std::string& a : args) {
        for (const std::string prefix : {"--sink=", "-sink="}) {
            if (a.rfind(prefix, 0) != 0) continue;
            try {
                sink = std::stoll(a.substr(prefix.size()));
            } catch (const std::exception&) {
                sink = -1;  // the harness itself refuses a malformed value
            }
            break;
        }
    }
    return sink;
}

/// Opt-in, for the per-PR delivery smoke: a run that delivers nothing fails
/// (Check). Off by default, so a benchmark records a zero like any result.
/// ns-3's CommandLine sets it: --BeeSensorBenchRequireDelivery=1.
GlobalValue g_requireDelivery("BeeSensorBenchRequireDelivery",
                              "Abort a beesensor run that delivers no data (the CI smoke)",
                              BooleanValue(false), MakeBooleanChecker());

/// Whether the harness accounts energy this run (--energyJ > 0).
bool HarnessEnergy(const bench::RunContext& run) {
    return run.energyJ > 0.0 && run.residualEnergy != nullptr;
}

/// Node i's BeeSensor, which the helper aggregates to the node.
Ptr<RoutingProtocol> Protocol(const bench::RunContext& run, uint32_t i) {
    Ptr<RoutingProtocol> p = run.nodes.Get(i)->GetObject<RoutingProtocol>();
    NS_ABORT_MSG_UNLESS(p, "beesensor: node " << i << " runs no BeeSensor");
    return p;
}

class BeeSensorArm : public bench::Arm {
public:
    std::string Name() const override { return "beesensor"; }
    void Configure(const bench::RunContext& scenario) override {
        g_sink = SinkArgument(scenario.args);
    }
    void Validate(const bench::RunContext& /*scenario*/) const override {
        NS_ABORT_MSG_IF(g_sink < 0, "beesensor: BeeSensor routes many-to-one to a sink; run it in "
                                    "converge mode (--sink=N)");
    }
    void InstallRouting(InternetStackHelper& internet, bench::RunContext& run) override {
        NS_ABORT_MSG_IF(g_sink < 0 || static_cast<uint64_t>(g_sink) >= run.nodes.GetN(),
                        "beesensor: --sink=" << g_sink << " names no node");
        m_helper.SetSinks(NodeContainer(run.nodes.Get(static_cast<uint32_t>(g_sink))));
        internet.SetRoutingHelper(m_helper);
    }
    int64_t AssignStreams(bench::RunContext& run, int64_t stream) override {
        return m_helper.AssignStreams(run.nodes, stream);
    }
    // InstallRouting only names the helper; the monitors BeeSensorHelper::Install
    // would add (a WifiLinkMonitor per wifi node, an EnergyMetricHook per node
    // with an energy source) are added here. routing-bench installs no ns-3
    // EnergySource: it integrates each radio's state itself (--energyJ > 0),
    // so the battery the core reads is the harness's residual fraction (#95).
    // With --energyJ=0 the core reads the hook, which finds no source: NaN.
    void AfterStack(bench::RunContext& run) override {
        SwarmMonitorHelper().Install(run.nodes);
        if (!HarnessEnergy(run)) return;
        for (uint32_t i = 0; i < run.nodes.GetN(); ++i) {
            Protocol(run, i)->SetEnergyReader(
                [fraction = run.residualEnergy, i] { return fraction(i); });
        }
    }
    void Check(bench::RunContext& run, const bench::Measurement& m) override {
        BooleanValue require;
        g_requireDelivery.GetValue(require);
        NS_ABORT_MSG_IF(require.Get() && m.DeliveredDataBytes() <= 0.0,
                        "beesensor: the run (seed " << run.seed << ") delivered no data");
        // Every core reads the harness's battery, or none at --energyJ=0.
        for (uint32_t i = 0; i < run.nodes.GetN(); ++i) {
            const double got = Protocol(run, i)->ResidualEnergyFraction();
            if (HarnessEnergy(run)) {
                const double want = run.residualEnergy(i);
                NS_ABORT_MSG_UNLESS(got == want, "beesensor: node " << i << "'s core reads " << got
                                                                    << ", the harness " << want);
            } else {
                NS_ABORT_MSG_UNLESS(std::isnan(got), "beesensor: node "
                                                         << i << "'s core reads " << got
                                                         << " with energy accounting off");
            }
        }
    }

private:
    BeeSensorHelper m_helper;
};

Ptr<bench::Arm> MakeBeeSensorArm() {
    return Create<BeeSensorArm>();
}

}  // namespace
}  // namespace beesensor

namespace bench {

void RegisterArms_beesensor();

void RegisterArms_beesensor() {
    RegisterArm("beesensor",
                "BeeSensor v0, standalone on swarm-core (Saleem, Ullah & Farooq 2012; from "
                "public secondary sources)",
                &beesensor::MakeBeeSensorArm);
}

}  // namespace bench
}  // namespace ns3
