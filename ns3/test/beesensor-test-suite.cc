// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// The `beesensor` test suite: every core/ test (core/test, the same list the
// standalone runner walks) as one ns-3 test case each, and the packet codec's
// roundtrip and fuzz (model/beesensor-header.h).
#include "../model/beesensor-header.h"
#include "beesensor-core-tests.h"

#include "ns3/packet.h"
#include "ns3/tag.h"
#include "ns3/test.h"

#include <algorithm>
#include <cstdint>
#include <ostream>
#include <random>
#include <string>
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
        NS_TEST_EXPECT_MSG_EQ(EncodedSize(5), 0u, "kind 5 is unknown");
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
                b[1] = static_cast<uint8_t>(1 + (i / 2) % 4);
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
    }
};

BeeSensorTestSuite g_beesensorTestSuite;

}  // namespace
}  // namespace beesensor
}  // namespace ns3
