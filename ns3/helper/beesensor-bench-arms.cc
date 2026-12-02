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
#include "ns3/routing-bench-arm.h"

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

/// The value of `--sink=N` among the harness's arguments, or -1.
int64_t SinkArgument(const std::vector<std::string>& args) {
    static const std::string kSink = "--sink=";
    int64_t sink = -1;
    for (const std::string& a : args) {
        if (a.rfind(kSink, 0) == 0) {
            try {
                sink = std::stoll(a.substr(kSink.size()));
            } catch (const std::exception&) {
                sink = -1;  // the harness itself refuses a malformed value
            }
        }
    }
    return sink;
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
    // with an energy source, the battery the core reads) are added here.
    void AfterStack(bench::RunContext& run) override { SwarmMonitorHelper().Install(run.nodes); }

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
