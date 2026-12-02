// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// A small WSN convergecast on BeeSensor: a static grid of sensors on 802.11b,
// every node but the sink sending a small UDP reading to the one sink at node
// 0, each node on a battery (BasicEnergySource + WifiRadioEnergyModel, read
// by the core through the EnergyMetricHook). Prints one ##FLOW## line per
// source and a ##TOTAL## line; a fixed --seed gives byte-identical output
// (org rule 5; the CI determinism leg runs it twice).
//
//   ./ns3 run "beesensor-example --seed=1 --side=4 --time=60"
//
// The benchmark scenario is sim-tools' WSN convergecast family (golden rule
// 13); this example only shows the module working.
#include "ns3/applications-module.h"
#include "ns3/basic-energy-source-helper.h"
#include "ns3/beesensor-helper.h"
#include "ns3/beesensor-routing-protocol.h"
#include "ns3/command-line.h"
#include "ns3/core-module.h"
#include "ns3/flow-monitor-helper.h"
#include "ns3/internet-module.h"
#include "ns3/ipv4-flow-classifier.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/swarm-core-module.h"
#include "ns3/wifi-module.h"
#include "ns3/wifi-radio-energy-model-helper.h"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <limits>

using namespace ns3;

namespace {

constexpr uint16_t kDataPort = 9;

}  // namespace

int main(int argc, char* argv[]) {
    uint32_t seed = 1;
    uint32_t side = 4;
    double spacing = 80.0;
    double range = 100.0;
    double interval = 2.0;
    double simTime = 60.0;
    double energyJ = 100.0;
    CommandLine cmd(__FILE__);
    cmd.AddValue("seed", "run number of the seeded streams (org rule 5)", seed);
    cmd.AddValue("side", "nodes per side of the grid (side x side nodes, the sink at node 0)",
                 side);
    cmd.AddValue("spacing", "grid spacing (m)", spacing);
    cmd.AddValue("range", "radio range (m)", range);
    cmd.AddValue("interval", "seconds between a source's readings", interval);
    cmd.AddValue("time", "simulated time (s)", simTime);
    cmd.AddValue("energy", "each node's initial energy (J)", energyJ);
    cmd.Parse(argc, argv);
    side = std::max<uint32_t>(side, 2);
    // the sources stop 5 s before the end, after the last one started
    simTime = std::max(simTime, 1.0 + 0.1 * side * side + 10.0);

    SwarmCoreSeed(seed);

    NodeContainer n;
    n.Create(side * side);
    const uint32_t nodes = n.GetN();

    MobilityHelper mobility;
    mobility.SetPositionAllocator("ns3::GridPositionAllocator", "MinX", DoubleValue(0.0), "MinY",
                                  DoubleValue(0.0), "DeltaX", DoubleValue(spacing), "DeltaY",
                                  DoubleValue(spacing), "GridWidth", UintegerValue(side),
                                  "LayoutType", StringValue("RowFirst"));
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(n);

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211b);
    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode",
                                 StringValue("DsssRate2Mbps"), "ControlMode",
                                 StringValue("DsssRate1Mbps"));
    YansWifiChannelHelper channel;
    channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
    channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange", DoubleValue(range));
    YansWifiPhyHelper phy;
    phy.SetChannel(channel.Create());
    WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");
    NetDeviceContainer devices = wifi.Install(phy, mac, n);

    BeeSensorHelper bee;
    bee.SetSinks(NodeContainer(n.Get(0)));
    bee.Install(n);

    // the batteries, then the EnergyMetricHook the core reads them through
    BasicEnergySourceHelper battery;
    battery.Set("BasicEnergySourceInitialEnergyJ", DoubleValue(energyJ));
    energy::EnergySourceContainer sources = battery.Install(n);
    WifiRadioEnergyModelHelper radio;
    radio.Install(devices, sources);
    SwarmMonitorHelper().Install(n);

    Ipv4AddressHelper addresses;
    addresses.SetBase("10.1.0.0", "255.255.0.0");
    Ipv4InterfaceContainer ifs = addresses.Assign(devices);

    int64_t stream = 0;
    stream += bee.AssignStreams(n, stream);
    stream += WifiHelper::AssignStreams(devices, stream);
    stream += InternetStackHelper().AssignStreams(n, stream);

    UdpServerHelper server(kDataPort);
    ApplicationContainer s = server.Install(n.Get(0));
    s.Start(Seconds(0.0));
    for (uint32_t i = 1; i < nodes; ++i) {
        UdpClientHelper client(ifs.GetAddress(0), kDataPort);
        client.SetAttribute("MaxPackets", UintegerValue(1000000));
        client.SetAttribute("Interval", TimeValue(Seconds(interval)));
        client.SetAttribute("PacketSize", UintegerValue(32));
        ApplicationContainer c = client.Install(n.Get(i));
        // staggered starts, so the first scouts do not all leave at once
        c.Start(Seconds(1.0 + 0.1 * i));
        c.Stop(Seconds(simTime - 5.0));
    }

    FlowMonitorHelper fm;
    Ptr<FlowMonitor> monitor = fm.InstallAll();

    Simulator::Stop(Seconds(simTime));
    Simulator::Run();

    monitor->CheckForLostPackets();
    Ptr<Ipv4FlowClassifier> classifier = DynamicCast<Ipv4FlowClassifier>(fm.GetClassifier());
    uint64_t tx = 0;
    uint64_t rx = 0;
    for (const auto& [id, st] : monitor->GetFlowStats()) {
        const Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow(id);
        if (t.destinationPort != kDataPort) continue;  // BeeSensor's own control
        tx += st.txPackets;
        rx += st.rxPackets;
        std::cout << "##FLOW## src=" << t.sourceAddress << " dst=" << t.destinationAddress
                  << " tx=" << st.txPackets << " rx=" << st.rxPackets << "\n";
    }
    double minEnergy = std::numeric_limits<double>::infinity();
    for (uint32_t i = 0; i < sources.GetN(); ++i) {
        Ptr<energy::EnergySource> e = sources.Get(i);
        minEnergy = std::min(minEnergy, e->GetEnergyFraction());
    }
    uint32_t sourcesWithPath = 0;
    for (uint32_t i = 1; i < nodes; ++i) {
        if (n.Get(i)->GetObject<ns3::beesensor::RoutingProtocol>()->Paths() > 0) ++sourcesWithPath;
    }
    char pdr[32];
    std::snprintf(pdr, sizeof pdr, "%.4f", tx ? static_cast<double>(rx) / tx : 0.0);
    char energy[32];
    std::snprintf(energy, sizeof energy, "%.4f", minEnergy);
    std::cout << "##TOTAL## protocol=beesensor nodes=" << nodes << " tx=" << tx << " rx=" << rx
              << " pdr=" << pdr << " sources_with_path=" << sourcesWithPath
              << " min_energy=" << energy << "\n";

    Simulator::Destroy();
    return 0;
}
