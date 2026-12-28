// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// The `beesensor` test suite: every core/ test (core/test, the same list the
// standalone runner walks) as one ns-3 test case each, the packet codec's
// roundtrip and fuzz (model/beesensor-header.h), and the adapter end to end on
// small static Wi-Fi topologies: delivery on a chain and a grid, the first
// event delivered in its forward scout, the battery read through the
// EnergyMetricHook, and determinism.
#include "../model/beesensor-header.h"
#include "beesensor-core-tests.h"

#include "ns3/basic-energy-source-helper.h"
#include "ns3/beesensor-helper.h"
#include "ns3/beesensor-routing-protocol.h"
#include "ns3/boolean.h"
#include "ns3/double.h"
#include "ns3/inet-socket-address.h"
#include "ns3/ipv4-header.h"
#include "ns3/ipv4-l3-protocol.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/mobility-helper.h"
#include "ns3/packet-sink-helper.h"
#include "ns3/nstime.h"
#include "ns3/packet.h"
#include "ns3/position-allocator.h"
#include "ns3/simulator.h"
#include "ns3/string.h"
#include "ns3/swarm-core-module.h"
#include "ns3/tag.h"
#include "ns3/test.h"
#include "ns3/udp-client-server-helper.h"
#include "ns3/uinteger.h"
#include "ns3/wifi-helper.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-phy.h"
#include "ns3/wifi-radio-energy-model-helper.h"
#include "ns3/yans-wifi-helper.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <ostream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ns3 {
namespace beesensor {
namespace {

/// A core test run as an ns-3 test case.
class CoreTestCase : public TestCase {
public:
    explicit CoreTestCase(const core::test::NamedTest& t)
        : TestCase(std::string("core: ") + t.name), m_test(t) {}

private:
    void DoRun() override {
        core::test::Checker c;
        m_test.run(c);
        for (const auto& f : c.failures()) {
            NS_TEST_EXPECT_MSG_EQ(true, false, f);
        }
    }
    core::test::NamedTest m_test;
};

/// A byte tag standing in for FlowMonitor's: it must survive both framings.
class MarkTag : public Tag {
public:
    static TypeId GetTypeId() {
        static TypeId tid = TypeId("ns3::beesensor::MarkTag")
                                .SetParent<Tag>()
                                .SetGroupName("BeeSensor")
                                .AddConstructor<MarkTag>();
        return tid;
    }
    TypeId GetInstanceTypeId() const override { return GetTypeId(); }
    uint32_t GetSerializedSize() const override { return 4; }
    void Serialize(TagBuffer i) const override { i.WriteU32(value); }
    void Deserialize(TagBuffer i) override { value = i.ReadU32(); }
    void Print(std::ostream& os) const override { os << value; }
    uint32_t value = 0;
};

std::vector<uint8_t> Bytes(Ptr<const Packet> p) {
    std::vector<uint8_t> out(p->GetSize());
    if (!out.empty()) p->CopyData(out.data(), p->GetSize());
    return out;
}

Ptr<Packet> FromBytes(const std::vector<uint8_t>& b) {
    // an empty vector's data() may be null, which Packet's constructor copies from
    if (b.empty()) return Create<Packet>();
    return Create<Packet>(b.data(), static_cast<uint32_t>(b.size()));
}

core::ForwardScout AScout() {
    return {7, 3, 2, 9000};
}

class ControlRoundtripTest : public TestCase {
public:
    ControlRoundtripTest()
        : TestCase("codec: every control kind roundtrips, bytes as the core's") {}

private:
    void DoRun() override {
        const std::vector<core::Message> all{
            AScout(),
            core::BackwardScout{7, 3, 1, 42, 4, core::kEnergyUnset},
            core::Swarm{3, 1, 42, 5, 4, 1234},
            core::Beacon{3, 4321},
        };
        for (const core::Message& m : all) {
            Ptr<Packet> p = MakeControlPacket(m);
            NS_TEST_EXPECT_MSG_EQ((Bytes(p) == core::encode(m)), true, "the core's bytes");
            NS_TEST_EXPECT_MSG_EQ(p->GetSize(), EncodedSize(core::encode(m)[1]), "EncodedSize");
            auto d = DecodeControlPacket(p);
            NS_TEST_ASSERT_MSG_EQ(d.has_value(), true, "decodes");
            NS_TEST_EXPECT_MSG_EQ((d->message == m), true, "the same message");
            NS_TEST_EXPECT_MSG_EQ((d->payload == nullptr), true, "no payload");
        }
        NS_TEST_EXPECT_MSG_EQ(EncodedSize(0), 0u, "kind 0 is unknown");
        NS_TEST_EXPECT_MSG_EQ(EncodedSize(6), 0u, "kind 6 is unknown");
    }
};

class ScoutPayloadTest : public TestCase {
public:
    ScoutPayloadTest() : TestCase("codec: a forward scout carries its event, tags and all") {}

private:
    void DoRun() override {
        Ptr<Packet> event = Create<Packet>(100);
        MarkTag tag;
        tag.value = 0xBEE5;
        event->AddByteTag(tag);
        Ptr<Packet> p = MakeControlPacket(AScout(), event);
        NS_TEST_EXPECT_MSG_EQ(p->GetSize(), EncodedSize(1) + 100, "scout then event");
        auto d = DecodeControlPacket(p);
        NS_TEST_ASSERT_MSG_EQ(d.has_value(), true, "decodes");
        NS_TEST_EXPECT_MSG_EQ((d->message == core::Message{AScout()}), true, "the scout");
        NS_TEST_ASSERT_MSG_EQ((d->payload != nullptr), true, "the event");
        NS_TEST_EXPECT_MSG_EQ(d->payload->GetSize(), 100u, "the event's size");
        MarkTag back;
        NS_TEST_EXPECT_MSG_EQ(d->payload->FindFirstMatchingByteTag(back), true, "the tag rides");
        NS_TEST_EXPECT_MSG_EQ(back.value, 0xBEE5u, "the tag's value");

        // only a forward scout carries a payload
        const core::Message others[] = {core::BackwardScout{1, 2, 3, 4, 5, 6},
                                        core::Swarm{1, 2, 3, 4, 5, 6}};
        for (const core::Message& m : others) {
            NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(MakeControlPacket(m, event)).has_value(),
                                  false, "trailing bytes after a message with no payload");
        }
    }
};

class DataHeaderTest : public TestCase {
public:
    DataHeaderTest() : TestCase("codec: the data header in front of the IP payload") {}

private:
    void DoRun() override {
        const core::DataHeader h{3, 1, 42, 2, 5000};
        Ptr<Packet> payload = Create<Packet>(64);
        MarkTag tag;
        tag.value = 17;
        payload->AddByteTag(tag);
        Ptr<Packet> p = AddDataHeader(payload, h);
        NS_TEST_EXPECT_MSG_EQ(p->GetSize(), EncodedSize(4) + 64, "header then payload");
        auto back = PeekDataHeader(p);
        NS_TEST_ASSERT_MSG_EQ(back.has_value(), true, "peeks");
        NS_TEST_EXPECT_MSG_EQ((*back == h), true, "the same header");
        NS_TEST_EXPECT_MSG_EQ(p->GetSize(), EncodedSize(4) + 64, "a peek removes nothing");
        Ptr<Packet> up = RemoveDataHeader(p);
        NS_TEST_EXPECT_MSG_EQ((Bytes(up) == Bytes(payload)), true, "the payload as sent");
        MarkTag seen;
        NS_TEST_EXPECT_MSG_EQ(up->FindFirstMatchingByteTag(seen), true, "the tag rides");

        // a data header is never control, and control is never data
        NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(p).has_value(), false, "data is not control");
        NS_TEST_EXPECT_MSG_EQ(PeekDataHeader(MakeControlPacket(AScout())).has_value(), false,
                              "a scout is not data");
        NS_TEST_EXPECT_MSG_EQ(PeekDataHeader(payload).has_value(), false, "no header");
    }
};

class FailsClosedTest : public TestCase {
public:
    FailsClosedTest() : TestCase("codec: malformed packets are refused") {}

private:
    void DoRun() override {
        std::vector<uint8_t> scout = core::encode(AScout());
        NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(Create<Packet>()).has_value(), false, "empty");
        NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(FromBytes({scout[0]})).has_value(), false,
                              "version only");
        for (std::size_t n = 2; n < scout.size(); ++n) {
            std::vector<uint8_t> cut(scout.begin(), scout.begin() + static_cast<long>(n));
            NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(FromBytes(cut)).has_value(), false,
                                  "truncated at " << n);
        }
        std::vector<uint8_t> v = scout;
        v[0] = static_cast<uint8_t>(core::kWireVersion + 1);
        NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(FromBytes(v)).has_value(), false,
                              "another version");
        v = scout;
        v[1] = 0x7F;
        NS_TEST_EXPECT_MSG_EQ(DecodeControlPacket(FromBytes(v)).has_value(), false,
                              "an unknown kind");
        std::vector<uint8_t> data = core::encode(core::DataHeader{});
        data.pop_back();
        NS_TEST_EXPECT_MSG_EQ(PeekDataHeader(FromBytes(data)).has_value(), false,
                              "a truncated data header");
    }
};

class FuzzTest : public TestCase {
public:
    FuzzTest() : TestCase("codec: seeded fuzz never crashes, and what decodes re-encodes") {}

private:
    void DoRun() override {
        std::mt19937 rng(20261202);  // a fixed seed: the same bytes every run (org rule 5)
        std::uniform_int_distribution<int> byte(0, 255);
        std::uniform_int_distribution<int> len(0, 48);
        uint32_t decoded = 0;
        for (int i = 0; i < 20000; ++i) {
            std::vector<uint8_t> b(static_cast<std::size_t>(len(rng)));
            for (auto& x : b)
                x = static_cast<uint8_t>(byte(rng));
            // half the time, a plausible front: the right version and a known kind
            if (b.size() >= 2 && (i % 2) == 0) {
                b[0] = core::kWireVersion;
                b[1] = static_cast<uint8_t>(1 + (i / 2) % 5);
            }
            Ptr<Packet> p = FromBytes(b);
            if (auto d = DecodeControlPacket(p)) {
                ++decoded;
                const std::vector<uint8_t> again = core::encode(d->message);
                NS_TEST_EXPECT_MSG_EQ(std::equal(again.begin(), again.end(), b.begin()), true,
                                      "the message re-encodes to the bytes it came from");
                const uint32_t rest = d->payload ? d->payload->GetSize() : 0;
                NS_TEST_EXPECT_MSG_EQ(again.size() + rest, b.size(), "nothing lost");
            }
            if (auto h = PeekDataHeader(p)) {
                ++decoded;
                const std::vector<uint8_t> again = core::encode(*h);
                NS_TEST_EXPECT_MSG_EQ(std::equal(again.begin(), again.end(), b.begin()), true,
                                      "the data header re-encodes to its bytes");
            }
        }
        NS_TEST_EXPECT_MSG_GT(decoded, 0u, "the fuzz reached the decoders' accepting paths");
    }
};

// ---- the adapter end to end ------------------------------------------------

constexpr uint16_t kDataPort = 9;

/// Static nodes on 802.11b with a sharp range, BeeSensor on every node, UDP
/// sources sending to one sink.
struct Scenario {
    std::vector<Vector> positions;
    uint32_t sink = 0;
    std::vector<uint32_t> sources;
    uint32_t packets = 10;
    double interval = 0.5;
    double time = 20.0;
    uint32_t seed = 1;
    bool battery = false;
    /// Set: node i's core reads energyReader(i) (SetEnergyReader), as in routing-bench.
    std::function<double(uint32_t)> energyReader;
    uint32_t packetSize = 32;
    int32_t downNode = -1;  ///< >= 0: this node goes down at downAt, up downFor later
    double downAt = 0;
    double downFor = 1.0;
    bool shutdown = false;  ///< down by Shutdown(), else by Crash()
    /// Set: downNode goes down from inside this trace source's sink instead,
    /// at its report number downReport, and is up again downFor later (0: from
    /// the same sink).
    std::string downOn;
    uint32_t downReport = 1;
    uint32_t relayMtu = 0;  ///< > 0: node 1's device MTU
    uint32_t lateSize = 0;  ///< > 0: each source also sends lateSize-byte events from lateAt
    double lateAt = 0;
    double queueMaxAge = 0;  ///< > 0: every node's deferred-queue MaxAge (s)
    double range = 100.0;
    bool pathRemovalByDance = false;  ///< every node's attribute PathRemovalByDance
    bool scoutSuppression = false;    ///< every node's attribute ScoutSuppression
};

struct ScenarioResult {
    std::map<uint32_t, uint32_t> rx;  ///< deliveries at the sink, by source node
    uint32_t rxTotal = 0;
    std::vector<uint32_t> paths;             ///< Paths() of each node at the end
    std::vector<double> energy;              ///< the core's battery reading, per node
    std::vector<double> batteries;           ///< the energy sources' own fraction (battery only)
    std::string trace;                       ///< every delivery: time, source, size
    std::vector<std::vector<int64_t>> txAt;  ///< each node's frame transmissions (ns)
    uint32_t relayFragments = 0;             ///< IPv4 fragments node 1 sent
    uint32_t relayDatagrams = 0;             ///< IPv4 datagrams node 1 sent, whole or fragment
    uint32_t beacons = 0;                    ///< Beacons sent, every node (ControlTx)
    uint32_t transit = 0;                    ///< transit foragers taken, every node
    std::vector<int32_t> routeBalance;       ///< RouteChanged added - removed, per node
    uint32_t pathsAtDown = 0;                ///< downNode's paths as it goes down
    uint32_t removedAtDown = 0;              ///< the removals it then reports
    double wentDownAt = -1;                  ///< when downOn took it down (s)
    uint32_t txAfterDown = 0;                ///< UDP packets it then sent at that instant
    uint32_t rxAfterDown = 0;                ///< and packets its applications got
};

/// Nodes on a line, `spacing` apart.
std::vector<Vector> Line(uint32_t n, double spacing) {
    std::vector<Vector> v;
    for (uint32_t i = 0; i < n; ++i)
        v.emplace_back(i * spacing, 0.0, 0.0);
    return v;
}

/// A side x side grid, `spacing` apart, row first.
std::vector<Vector> Grid(uint32_t side, double spacing) {
    std::vector<Vector> v;
    for (uint32_t y = 0; y < side; ++y) {
        for (uint32_t x = 0; x < side; ++x)
            v.emplace_back(x * spacing, y * spacing, 0.0);
    }
    return v;
}

ScenarioResult RunScenario(const Scenario& s) {
    SwarmCoreSeed(s.seed);
    NodeContainer n;
    n.Create(static_cast<uint32_t>(s.positions.size()));
    Ptr<ListPositionAllocator> alloc = CreateObject<ListPositionAllocator>();
    for (const Vector& p : s.positions)
        alloc->Add(p);
    MobilityHelper mobility;
    mobility.SetPositionAllocator(alloc);
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(n);

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211b);
    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode",
                                 StringValue("DsssRate2Mbps"), "ControlMode",
                                 StringValue("DsssRate1Mbps"));
    YansWifiChannelHelper channel;
    channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
    channel.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange", DoubleValue(s.range));
    YansWifiPhyHelper phy;
    phy.SetChannel(channel.Create());
    WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");
    NetDeviceContainer devices = wifi.Install(phy, mac, n);
    if (s.relayMtu > 0) devices.Get(1)->SetMtu(static_cast<uint16_t>(s.relayMtu));

    BeeSensorHelper bee;
    bee.SetSinks(NodeContainer(n.Get(s.sink)));
    bee.Install(n);
    for (uint32_t i = 0; i < n.GetN(); ++i) {
        Ptr<RoutingProtocol> bs = n.Get(i)->GetObject<RoutingProtocol>();
        if (s.pathRemovalByDance) bs->SetAttribute("PathRemovalByDance", BooleanValue(true));
        if (s.scoutSuppression) bs->SetAttribute("ScoutSuppression", BooleanValue(true));
    }
    // an EnergySourceContainer is an Object: never copy-assigned, only kept
    std::vector<Ptr<energy::EnergySource>> sources;
    if (s.battery) {
        BasicEnergySourceHelper battery;
        battery.Set("BasicEnergySourceInitialEnergyJ", DoubleValue(5.0));
        const energy::EnergySourceContainer installed = battery.Install(n);
        WifiRadioEnergyModelHelper radio;
        radio.Install(devices, installed);
        SwarmMonitorHelper().Install(n);
        for (uint32_t i = 0; i < installed.GetN(); ++i)
            sources.push_back(installed.Get(i));
    }
    if (s.energyReader) {
        for (uint32_t i = 0; i < n.GetN(); ++i) {
            n.Get(i)->GetObject<RoutingProtocol>()->SetEnergyReader(
                [reader = s.energyReader, i] { return reader(i); });
        }
    }
    Ipv4AddressHelper addresses;
    addresses.SetBase("10.1.0.0", "255.255.0.0");
    Ipv4InterfaceContainer ifs = addresses.Assign(devices);
    int64_t stream = 0;
    stream += bee.AssignStreams(n, stream);
    stream += WifiHelper::AssignStreams(devices, stream);
    InternetStackHelper().AssignStreams(n, stream);

    ScenarioResult r;
    std::map<Ipv4Address, uint32_t> byAddress;
    for (uint32_t i = 0; i < n.GetN(); ++i)
        byAddress[ifs.GetAddress(i)] = i;
    std::ostringstream trace;
    PacketSinkHelper sinkApp("ns3::UdpSocketFactory",
                             InetSocketAddress(Ipv4Address::GetAny(), kDataPort));
    ApplicationContainer sinkApps = sinkApp.Install(n.Get(s.sink));
    sinkApps.Get(0)->TraceConnectWithoutContext(
        "Rx", Callback<void, Ptr<const Packet>, const Address&>([&](Ptr<const Packet> p,
                                                                    const Address& from) {
            const uint32_t src = byAddress[InetSocketAddress::ConvertFrom(from).GetIpv4()];
            ++r.rx[src];
            ++r.rxTotal;
            trace << Simulator::Now().GetNanoSeconds() << ' ' << src << ' ' << p->GetSize() << '\n';
        }));
    for (const uint32_t i : s.sources) {
        UdpClientHelper client(ifs.GetAddress(s.sink), kDataPort);
        client.SetAttribute("MaxPackets", UintegerValue(s.packets));
        client.SetAttribute("Interval", TimeValue(Seconds(s.interval)));
        client.SetAttribute("PacketSize", UintegerValue(s.packetSize));
        ApplicationContainer c = client.Install(n.Get(i));
        c.Start(Seconds(1.0 + 0.1 * i));
        if (s.lateSize > 0) {
            client.SetAttribute("PacketSize", UintegerValue(s.lateSize));
            ApplicationContainer late = client.Install(n.Get(i));
            late.Start(Seconds(s.lateAt));
        }
    }

    std::function<void()> report;  // downOn's sink
    if (!s.downOn.empty()) {
        Ptr<RoutingProtocol> down =
            n.Get(static_cast<uint32_t>(s.downNode))->GetObject<RoutingProtocol>();
        report = [&r, &s, p = PeekPointer(down), seen = 0u]() mutable {
            if (++seen != s.downReport) return;
            r.wentDownAt = Simulator::Now().GetSeconds();
            r.txAfterDown = 0;
            r.rxAfterDown = 0;
            s.shutdown ? p->Shutdown() : p->Crash();
            if (s.downFor > 0) {
                Simulator::Schedule(Seconds(s.downFor), &RoutingProtocol::Start, p);
            } else {
                p->Start();
            }
        };
        // UDP only: the stack answers a dropped event with ICMP
        constexpr uint8_t kUdp = 17;
        const auto atThatInstant = [&r] { return Simulator::Now().GetSeconds() == r.wentDownAt; };
        Ptr<Ipv4L3Protocol> l3 = down->GetObject<Ipv4L3Protocol>();
        l3->TraceConnectWithoutContext(
            "Tx", Callback<void, Ptr<const Packet>, Ptr<Ipv4>, uint32_t>(
                      [&r, atThatInstant](Ptr<const Packet> p, Ptr<Ipv4>, uint32_t) {
                          Ipv4Header ip;
                          p->PeekHeader(ip);
                          if (atThatInstant() && ip.GetProtocol() == kUdp) ++r.txAfterDown;
                      }));
        l3->TraceConnectWithoutContext(
            "LocalDeliver",
            Callback<void, const Ipv4Header&, Ptr<const Packet>, uint32_t>(
                [&r, atThatInstant](const Ipv4Header& ip, Ptr<const Packet>, uint32_t) {
                    if (atThatInstant() && ip.GetProtocol() == kUdp) ++r.rxAfterDown;
                }));
        if (s.downOn == "Drop") {
            l3->TraceConnectWithoutContext(
                s.downOn,
                Callback<void, const Ipv4Header&, Ptr<const Packet>, Ipv4L3Protocol::DropReason,
                         Ptr<Ipv4>, uint32_t>([&report](const Ipv4Header&, Ptr<const Packet>,
                                                        Ipv4L3Protocol::DropReason, Ptr<Ipv4>,
                                                        uint32_t) { report(); }));
        } else if (s.downOn == "RouteChanged") {
            down->TraceConnectWithoutContext(
                s.downOn, Callback<void, Ipv4Address, Ipv4Address, bool>(
                              [&report](Ipv4Address, Ipv4Address, bool) { report(); }));
        } else if (s.downOn == "DataDecision") {
            down->TraceConnectWithoutContext(
                s.downOn, Callback<void, Ipv4Address, swarm::core::RouteAction>(
                              [&report](Ipv4Address, swarm::core::RouteAction) { report(); }));
        } else if (s.downOn == "ControlTx") {
            down->TraceConnectWithoutContext(s.downOn,
                                             Callback<void, uint8_t, bool, uint32_t>(
                                                 [&report](uint8_t, bool, uint32_t) { report(); }));
        } else {
            down->TraceConnectWithoutContext(
                s.downOn,
                Callback<void, uint8_t, uint32_t>([&report](uint8_t, uint32_t) { report(); }));
        }
    } else if (s.downNode >= 0) {
        Ptr<RoutingProtocol> down =
            n.Get(static_cast<uint32_t>(s.downNode))->GetObject<RoutingProtocol>();
        Simulator::Schedule(Seconds(s.downAt), [&r, down] {
            r.pathsAtDown = down->Paths();
            r.removedAtDown = 0;  // what Paths() expired is not the node going down
        });
        Simulator::Schedule(Seconds(s.downAt),
                            s.shutdown ? &RoutingProtocol::Shutdown : &RoutingProtocol::Crash,
                            down);
        Simulator::Schedule(Seconds(s.downAt + s.downFor), &RoutingProtocol::Start, down);
    }
    if (s.queueMaxAge > 0) {
        for (uint32_t i = 0; i < n.GetN(); ++i) {
            n.Get(i)->GetObject<RoutingProtocol>()->GetDeferredQueue()->SetAttribute(
                "MaxAge", TimeValue(Seconds(s.queueMaxAge)));
        }
    }
    if (n.GetN() > 1) {
        // what the relay's IP layer sends, a fragment told by its header
        n.Get(1)->GetObject<Ipv4L3Protocol>()->TraceConnectWithoutContext(
            "Tx", Callback<void, Ptr<const Packet>, Ptr<Ipv4>, uint32_t>(
                      [&r](Ptr<const Packet> p, Ptr<Ipv4>, uint32_t) {
                          Ipv4Header ip;
                          p->PeekHeader(ip);
                          ++r.relayDatagrams;
                          if (!ip.IsLastFragment() || ip.GetFragmentOffset() != 0) {
                              ++r.relayFragments;
                          }
                      }));
    }
    for (uint32_t i = 0; i < n.GetN(); ++i) {
        n.Get(i)->GetObject<RoutingProtocol>()->TraceConnectWithoutContext(
            "ControlTx",
            Callback<void, uint8_t, bool, uint32_t>([&r](uint8_t kind, bool, uint32_t) {
                if (kind == static_cast<uint8_t>(core::Kind::Beacon)) ++r.beacons;
            }));
    }
    r.routeBalance.resize(n.GetN());
    for (uint32_t i = 0; i < n.GetN(); ++i) {
        n.Get(i)->GetObject<RoutingProtocol>()->TraceConnectWithoutContext(
            "RouteChanged", Callback<void, Ipv4Address, Ipv4Address, bool>(
                                [&r, &s, i](Ipv4Address, Ipv4Address, bool added) {
                                    r.routeBalance[i] += added ? 1 : -1;
                                    if (!added && static_cast<int32_t>(i) == s.downNode &&
                                        Simulator::Now() == Seconds(s.downAt)) {
                                        ++r.removedAtDown;
                                    }
                                }));
    }
    r.txAt.resize(n.GetN());
    for (uint32_t i = 0; i < n.GetN(); ++i) {
        Ptr<WifiNetDevice> w = DynamicCast<WifiNetDevice>(devices.Get(i));
        w->GetPhy()->TraceConnectWithoutContext(
            "PhyTxBegin",
            Callback<void, Ptr<const Packet>, double>([&r, i](Ptr<const Packet>, double) {
                r.txAt[i].push_back(Simulator::Now().GetNanoSeconds());
            }));
    }
    Simulator::Stop(Seconds(s.time));
    Simulator::Run();
    for (uint32_t i = 0; i < n.GetN(); ++i) {
        Ptr<RoutingProtocol> bs = n.Get(i)->GetObject<RoutingProtocol>();
        r.paths.push_back(bs->Paths());
        r.transit += bs->TransitReceived();
        r.energy.push_back(bs->ResidualEnergyFraction());
    }
    for (const Ptr<energy::EnergySource>& e : sources)
        r.batteries.push_back(e->GetEnergyFraction());
    r.trace = trace.str();
    Simulator::Destroy();
    return r;
}

/// Deliveries at the sink in [from, to) seconds.
uint32_t DeliveredBetween(const ScenarioResult& r, double from, double to) {
    uint32_t n = 0;
    std::istringstream in(r.trace);
    int64_t ns = 0;
    uint32_t src = 0;
    uint32_t size = 0;
    while (in >> ns >> src >> size) {
        if (ns >= from * 1e9 && ns < to * 1e9) ++n;
    }
    return n;
}

/// Deliveries at the sink of `size`-byte events.
uint32_t Delivered(const ScenarioResult& r, uint32_t size) {
    uint32_t n = 0;
    std::istringstream in(r.trace);
    int64_t ns = 0;
    uint32_t src = 0;
    uint32_t got = 0;
    while (in >> ns >> src >> got) {
        if (got == size) ++n;
    }
    return n;
}

/// Frames node `node` began to transmit in [from, to) seconds.
uint32_t TxBetween(const ScenarioResult& r, uint32_t node, double from, double to) {
    return static_cast<uint32_t>(
        std::count_if(r.txAt[node].begin(), r.txAt[node].end(),
                      [&](int64_t ns) { return ns >= from * 1e9 && ns < to * 1e9; }));
}

class ChainDeliveryTest : public TestCase {
public:
    ChainDeliveryTest() : TestCase("adapter: a 3-node chain delivers every event to the sink") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);  // range 100 m: each node hears its neighbours only
        s.sources = {2};
        s.time = 12.0;  // the last event leaves at 5.7 s; the path idles out 10 s later
        const ScenarioResult r = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(r.rx.contains(2) ? r.rx.at(2) : 0u, s.packets,
                              "every event of the source two hops away");
        NS_TEST_EXPECT_MSG_GT(r.paths[2], 0u, "the source holds a path");
        NS_TEST_EXPECT_MSG_EQ(r.paths[1], 0u, "a relay holds no path of its own");
    }
};

class DanceRemovalChainTest : public TestCase {
public:
    DanceRemovalChainTest()
        : TestCase("adapter: PathRemovalByDance reaches the core; the chain still delivers") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.packets = 30;  // three times a full path's 10 foragers: swarms must refill it
        s.time = 25.0;
        s.pathRemovalByDance = true;
        const ScenarioResult r = RunScenario(s);
        NS_TEST_EXPECT_MSG_GT_OR_EQ((r.rx.contains(2) ? r.rx.at(2) : 0u) * 10, s.packets * 9,
                                    "at least 90 % of the events with the switch on");
    }
};

class ScoutSuppressionGridTest : public TestCase {
public:
    ScoutSuppressionGridTest()
        : TestCase("adapter: ScoutSuppression carries beacons and transit foragers; a 3x3 grid "
                   "still delivers") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Grid(3, 80.0);
        s.sources = {7, 8};  // neighbours: 8 starts 0.1 s after 7 and hears its scout
        s.interval = 1.0;
        s.scoutSuppression = true;
        const ScenarioResult r = RunScenario(s);
        // the mechanism itself, through the adapter: a beacon went out, and a
        // neighbour's events reached a beaconing source as transit foragers
        NS_TEST_EXPECT_MSG_GT(r.beacons, 0u, "a source beaconed its path");
        NS_TEST_EXPECT_MSG_GT(r.transit, 0u, "transit foragers reached a beaconing source");
        Scenario off = s;
        off.scoutSuppression = false;
        const ScenarioResult o = RunScenario(off);
        NS_TEST_EXPECT_MSG_EQ(o.beacons + o.transit, 0u, "switch off: no beacon, no transit");
        for (const uint32_t i : s.sources) {
            NS_TEST_EXPECT_MSG_GT(r.rx.contains(i) ? r.rx.at(i) : 0u, 0u,
                                  "source " << i << " reaches the sink");
        }
        const uint32_t tx = s.packets * static_cast<uint32_t>(s.sources.size());
        NS_TEST_EXPECT_MSG_GT_OR_EQ(r.rxTotal * 10, tx * 9, "at least 90 % delivered");
    }
};

class GridDeliveryTest : public TestCase {
public:
    GridDeliveryTest() : TestCase("adapter: on a 3x3 grid every source reaches the corner sink") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Grid(3, 80.0);  // diagonals (113 m) out of range: up to 4 hops
        s.sources = {1, 2, 3, 4, 5, 6, 7, 8};
        s.interval = 1.0;
        const ScenarioResult r = RunScenario(s);
        for (const uint32_t i : s.sources) {
            NS_TEST_EXPECT_MSG_GT(r.rx.contains(i) ? r.rx.at(i) : 0u, 0u,
                                  "source " << i << " reaches the sink");
        }
        const uint32_t tx = s.packets * static_cast<uint32_t>(s.sources.size());
        NS_TEST_EXPECT_MSG_GT_OR_EQ(r.rxTotal * 10, tx * 9, "at least 90 % delivered");
    }
};

class EventInScoutTest : public TestCase {
public:
    EventInScoutTest() : TestCase("adapter: the first event rides in the forward scout") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.packets = 1;  // one event, sent while the source has no path
        s.time = 5.0;
        const ScenarioResult r = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(r.rxTotal, 1u, "the scout's event is delivered at the sink");
        NS_TEST_EXPECT_MSG_GT(r.paths[2], 0u, "and its backward scout opened a path");
    }
};

class EnergyPortTest : public TestCase {
public:
    EnergyPortTest()
        : TestCase("adapter: the core reads the battery through the EnergyMetricHook") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.battery = true;
        const ScenarioResult r = RunScenario(s);
        NS_TEST_ASSERT_MSG_EQ(r.batteries.size(), r.energy.size(), "a battery per node");
        for (std::size_t i = 0; i < r.energy.size(); ++i) {
            NS_TEST_EXPECT_MSG_EQ_TOL(r.energy[i], r.batteries[i], 1e-12,
                                      "node " << i << " reads its own battery");
            NS_TEST_EXPECT_MSG_LT(r.energy[i], 1.0, "node " << i << " spent energy");
        }
        Scenario none = s;
        none.battery = false;
        const ScenarioResult u = RunScenario(none);
        NS_TEST_EXPECT_MSG_EQ(std::isnan(u.energy[2]), true, "no battery: no evidence (NaN)");
    }
};

/// A battery that drains with time, different on each node: what routing-bench's
/// RunContext::residualEnergy gives (#95).
double HarnessFraction(uint32_t node) {
    return 0.9 - 0.1 * node - 0.01 * Simulator::Now().GetSeconds();
}

class EnergyReaderTest : public TestCase {
public:
    EnergyReaderTest()
        : TestCase("adapter: the core reads a harness's battery through SetEnergyReader") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.energyReader = &HarnessFraction;
        const ScenarioResult r = RunScenario(s);
        NS_TEST_EXPECT_MSG_GT(r.rxTotal, 0u, "the chain delivers");
        for (uint32_t i = 0; i < r.energy.size(); ++i) {
            // read at the run's end, s.time: the reader is read on every call
            NS_TEST_EXPECT_MSG_EQ_TOL(r.energy[i], 0.9 - 0.1 * i - 0.01 * s.time, 1e-12,
                                      "node " << i << " reads the harness's fraction");
        }
        // the reader wins over an energy source on the node
        Scenario both = s;
        both.battery = true;
        const ScenarioResult b = RunScenario(both);
        for (uint32_t i = 0; i < b.energy.size(); ++i) {
            NS_TEST_EXPECT_MSG_EQ_TOL(b.energy[i], 0.9 - 0.1 * i - 0.01 * s.time, 1e-12,
                                      "node " << i << " reads the reader, not its battery");
        }
    }
};

class SinkRestartTest : public TestCase {
public:
    SinkRestartTest() : TestCase("adapter: a sink that crashes and restarts serves again") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.packets = 40;
        s.interval = 0.25;  // events from 1.2 s to 10.95 s
        s.time = 14.0;
        s.downNode = 0;  // the sink, down from 3 s to 4 s, with swarms pending
        s.downAt = 3.0;
        const ScenarioResult r = RunScenario(s);
        NS_TEST_EXPECT_MSG_GT(DeliveredBetween(r, 6.0, 1e9), 10u,
                              "events reach the restarted sink");
        NS_TEST_EXPECT_MSG_GT(r.paths[2], 0u, "the source holds a path to it");
    }
};

class DownRelayTest : public TestCase {
public:
    DownRelayTest() : TestCase("adapter: a relay that is down routes no forager") {}

private:
    void DoRun() override {
        for (const bool shutdown : {false, true}) {
            Scenario s;
            s.positions = Line(3, 80.0);  // the relay is the only path
            s.sources = {2};
            s.packets = 40;
            s.interval = 0.25;  // events from 1.2 s to 10.95 s
            s.time = 16.0;
            s.downNode = 1;
            s.downAt = 4.0;
            s.downFor = 2.0;
            s.shutdown = shutdown;
            const ScenarioResult r = RunScenario(s);
            const std::string how = shutdown ? "shutdown" : "crash";
            NS_TEST_EXPECT_MSG_EQ(DeliveredBetween(r, 4.05, 6.0), 0u,
                                  how << ": nothing passes the relay while it is down");
            // (its radio stays up and still acknowledges frames at the MAC:
            // only routing is down, so what is checked is that nothing passes)
            NS_TEST_EXPECT_MSG_GT(DeliveredBetween(r, 8.0, 1e9), 0u,
                                  how << ": deliveries resume once it is back");
        }
    }
};

class DownWhileScoutWaitsTest : public TestCase {
public:
    DownWhileScoutWaitsTest()
        : TestCase("adapter: a scout waiting out its jitter does not outlive its node") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(2, 500.0);  // the sink is out of reach: only scouts leave
        s.sources = {1};
        s.packets = 20;
        s.interval = 0.25;
        s.time = 5.0;
        const double first = 1.1;  // the first event; its scout leaves up to 10 ms later
        NS_TEST_EXPECT_MSG_GT(TxBetween(RunScenario(s), 1, first, first + 0.02), 0u,
                              "with no crash the scout leaves");
        for (const bool shutdown : {false, true}) {
            s.downNode = 1;
            s.downAt = first + 1e-6;
            s.downFor = 0.5;
            s.shutdown = shutdown;
            const ScenarioResult r = RunScenario(s);
            const std::string how = shutdown ? "shutdown" : "crash";
            NS_TEST_EXPECT_MSG_EQ(TxBetween(r, 1, s.downAt, s.downAt + s.downFor), 0u,
                                  how << ": nothing leaves while the node is down");
            NS_TEST_EXPECT_MSG_GT(TxBetween(r, 1, s.downAt + s.downFor, 1e9), 0u,
                                  how << ": it scouts again once it is back");
        }
    }
};

class DownFromSinkTest : public TestCase {
public:
    DownFromSinkTest() : TestCase("adapter: a trace sink may take its node down and up") {}

private:
    void DoRun() override {
        // swarm-adapter-ns3 allows Shutdown, Crash and Start from a trace sink:
        // the core that reports is then still at work (#201)
        for (const std::string on : {"RouteChanged", "DataDecision", "ControlTx", "ControlRx"}) {
            for (const int32_t node : {0, 1, 2}) {  // the sink, the relay, the source
                for (const uint32_t report : {1u, 2u, 5u}) {
                    for (const double downFor : {0.0, 0.5}) {
                        Scenario s;
                        s.positions = Line(3, 80.0);
                        s.sources = {2};
                        s.packets = 20;
                        s.interval = 0.25;  // events from 1.2 s to 5.95 s
                        s.time = 8.0;
                        s.downNode = node;
                        s.downOn = on;
                        s.downReport = report;
                        s.downFor = downFor;
                        s.shutdown = report == 2;
                        const ScenarioResult r = RunScenario(s);
                        if (r.wentDownAt < 0) continue;  // that node has no such report
                        ++m_downs[on];
                        std::ostringstream what;
                        what << on << " report " << report << " at node " << node << ", up after "
                             << downFor << " s: ";
                        // an event sent after the restart, not the one in hand
                        const double next = r.wentDownAt + downFor + s.interval;
                        NS_TEST_EXPECT_MSG_LT(next, 5.95, what.str() << "events follow");
                        NS_TEST_EXPECT_MSG_GT(DeliveredBetween(r, next, 1e9), 0u,
                                              what.str() << "deliveries resume");
                        NS_TEST_EXPECT_MSG_EQ(r.txAfterDown, 0u,
                                              what.str() << "nothing of the old life leaves");
                        NS_TEST_EXPECT_MSG_EQ(r.rxAfterDown, 0u, what.str() << "nor is delivered");
                    }
                }
            }
        }
        // of 18 each: only the source holds a path, the one; only the relay and
        // the sink decide on foragers; few scouts pass a node a fifth time
        const std::map<std::string, uint32_t> expected{
            {"RouteChanged", 2}, {"DataDecision", 12}, {"ControlTx", 14}, {"ControlRx", 14}};
        for (const auto& [on, downs] : expected)
            NS_TEST_EXPECT_MSG_EQ(m_downs[on], downs, on << ": reports that took a node down");
        // the drop of a held event that is too old: found by the purge before
        // the next event, or by the purge before a retry scout
        for (const double maxAge : {0.2, 0.6, 1.0}) {
            Scenario s;
            s.positions = Line(2, 500.0);  // the sink is out of reach: events are held
            s.sources = {1};
            s.packets = 20;
            s.interval = 0.25;
            s.time = 8.0;
            s.queueMaxAge = maxAge;
            s.downNode = 1;
            s.downOn = "Drop";
            s.downFor = 0.5;
            const ScenarioResult r = RunScenario(s);
            NS_TEST_EXPECT_MSG_GT(r.wentDownAt, 0.0, "a dropped event took the node down");
            NS_TEST_EXPECT_MSG_GT(TxBetween(r, 1, r.wentDownAt + s.downFor, 1e9), 0u,
                                  "and the node scouts again once it is back");
        }
    }
    std::map<std::string, uint32_t> m_downs;
};

class DownSourceTest : public TestCase {
public:
    DownSourceTest() : TestCase("adapter: a node going down reports its paths removed") {}

private:
    void DoRun() override {
        for (const bool shutdown : {false, true}) {
            Scenario s;
            s.positions = Line(3, 80.0);
            s.sources = {2};
            s.packets = 40;
            s.interval = 0.25;  // events from 1.2 s to 10.95 s
            s.time = 14.0;
            s.downNode = 2;  // the source, which holds the path
            s.downAt = 4.0;
            s.shutdown = shutdown;
            const ScenarioResult r = RunScenario(s);
            const std::string how = shutdown ? "shutdown" : "crash";
            NS_TEST_EXPECT_MSG_GT(r.pathsAtDown, 0u, how << ": it held a path");
            NS_TEST_EXPECT_MSG_EQ(r.removedAtDown, r.pathsAtDown,
                                  how << ": each path is reported removed, once");
            NS_TEST_EXPECT_MSG_EQ(r.routeBalance[2], static_cast<int32_t>(r.paths[2]),
                                  how << ": added - removed is what it holds at the end");
        }
    }
};

class RetryStopsTest : public TestCase {
public:
    RetryStopsTest()
        : TestCase("adapter: scout retries stop once the queue has dropped every held event") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(2, 500.0);  // the sink is out of reach: no scout is ever answered
        s.sources = {1};
        s.packets = 3;  // one in the first scout, two held
        s.interval = 0.25;
        s.queueMaxAge = 2.0;  // the two held events age out by 3.6 s
        s.time = 15.0;
        const ScenarioResult r = RunScenario(s);
        NS_TEST_EXPECT_MSG_GT(TxBetween(r, 1, 0.0, 3.0), 0u, "the source scouts while events wait");
        NS_TEST_EXPECT_MSG_EQ(TxBetween(r, 1, 6.0, 15.0), 0u,
                              "and stops once its queue holds none");
    }
};

class MixedMtuTest : public TestCase {
public:
    MixedMtuTest() : TestCase("adapter: a relay with a smaller MTU does not fragment a forager") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.relayMtu = 1500;  // the source's is 802.11's 2296
        s.time = 12.0;
        // a forward scout: the first event is a 2000-byte one, with no path
        // yet; it fits the source's MTU, not the relay's
        s.packetSize = 2000;
        const ScenarioResult scout = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(scout.rxTotal, 0u, "the relay does not rebroadcast the scout");
        NS_TEST_EXPECT_MSG_EQ(scout.relayFragments, 0u, "and sends no fragment of it");
        // foragers: small events open and use the path first, then
        // 2000-byte ones follow on it
        s.packetSize = 100;
        s.lateSize = 2000;
        s.lateAt = 4.0;  // the small ones run 1.2 s to 5.7 s: the path is up
        const ScenarioResult foragers = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(Delivered(foragers, 100), s.packets, "the small events pass");
        NS_TEST_EXPECT_MSG_EQ(Delivered(foragers, 2000), 0u,
                              "the large ones on the same path are refused at the relay");
        NS_TEST_EXPECT_MSG_GT(foragers.relayDatagrams, 0u, "the relay did forward foragers");
        NS_TEST_EXPECT_MSG_EQ(foragers.relayFragments, 0u, "and never a fragment");
        // the control: 1000 bytes fit every hop
        s.packetSize = 1000;
        s.lateSize = 0;
        const ScenarioResult fits = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(fits.rxTotal, s.packets, "an event that fits every hop is delivered");
    }
};

class OversizeEventTest : public TestCase {
public:
    OversizeEventTest() : TestCase("adapter: an event too large for one frame is refused") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Line(3, 80.0);
        s.sources = {2};
        s.packetSize = 2400;  // over 802.11's 2296-byte MTU: it would fragment
        s.time = 12.0;
        const ScenarioResult big = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(big.rxTotal, 0u, "nothing half-delivered");
        NS_TEST_EXPECT_MSG_EQ(big.paths[2], 0u, "and no scout went out for it");
        s.packetSize = 2000;  // fits, wrapped in a forward scout
        const ScenarioResult fits = RunScenario(s);
        NS_TEST_EXPECT_MSG_EQ(fits.rxTotal, s.packets, "a large event that fits is delivered");
    }
};

class DeterminismTest : public TestCase {
public:
    DeterminismTest()
        : TestCase("adapter: a fixed seed gives the same deliveries, byte for byte") {}

private:
    void DoRun() override {
        Scenario s;
        s.positions = Grid(3, 80.0);
        s.sources = {2, 5, 7, 8};
        s.interval = 1.0;
        s.seed = 7;
        const ScenarioResult a = RunScenario(s);
        const ScenarioResult b = RunScenario(s);
        NS_TEST_EXPECT_MSG_GT(a.rxTotal, 0u, "something is delivered");
        NS_TEST_EXPECT_MSG_EQ(a.trace, b.trace, "the same deliveries at the same times");
    }
};

class BeeSensorTestSuite : public TestSuite {
public:
    BeeSensorTestSuite() : TestSuite("beesensor", Type::UNIT) {
        for (const auto& t : core::test::AllTests()) {
            AddTestCase(new CoreTestCase(t), Duration::QUICK);
        }
        AddTestCase(new ControlRoundtripTest, Duration::QUICK);
        AddTestCase(new ScoutPayloadTest, Duration::QUICK);
        AddTestCase(new DataHeaderTest, Duration::QUICK);
        AddTestCase(new FailsClosedTest, Duration::QUICK);
        AddTestCase(new FuzzTest, Duration::QUICK);
        AddTestCase(new ChainDeliveryTest, Duration::QUICK);
        AddTestCase(new DanceRemovalChainTest, Duration::QUICK);
        AddTestCase(new ScoutSuppressionGridTest, Duration::QUICK);
        AddTestCase(new GridDeliveryTest, Duration::QUICK);
        AddTestCase(new EventInScoutTest, Duration::QUICK);
        AddTestCase(new EnergyPortTest, Duration::QUICK);
        AddTestCase(new EnergyReaderTest, Duration::QUICK);
        AddTestCase(new SinkRestartTest, Duration::QUICK);
        AddTestCase(new DownRelayTest, Duration::QUICK);
        AddTestCase(new DownWhileScoutWaitsTest, Duration::QUICK);
        AddTestCase(new DownFromSinkTest, Duration::QUICK);
        AddTestCase(new DownSourceTest, Duration::QUICK);
        AddTestCase(new RetryStopsTest, Duration::QUICK);
        AddTestCase(new MixedMtuTest, Duration::QUICK);
        AddTestCase(new OversizeEventTest, Duration::QUICK);
        AddTestCase(new DeterminismTest, Duration::QUICK);
    }
};

BeeSensorTestSuite g_beesensorTestSuite;

}  // namespace
}  // namespace beesensor
}  // namespace ns3
