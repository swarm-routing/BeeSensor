// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
#include "beesensor-header.h"

#include <utility>
#include <variant>
#include <vector>

namespace ns3 {
namespace beesensor {

namespace {

/// The kind byte follows the version byte (core/beesensor-wire.cc).
constexpr uint32_t kKindOffset = 1;

std::vector<uint8_t> Bytes(Ptr<const Packet> p, uint32_t n) {
    std::vector<uint8_t> out(n);
    if (n > 0) p->CopyData(out.data(), n);
    return out;
}

/// The message at the front of `p` and its size; nullopt when `p` does not
/// start with one whole message.
std::optional<std::pair<core::Message, uint32_t>> DecodeFront(Ptr<const Packet> p) {
    if (!p || p->GetSize() <= kKindOffset) return std::nullopt;
    const std::vector<uint8_t> head = Bytes(p, kKindOffset + 1);
    const uint32_t size = EncodedSize(head[kKindOffset]);
    if (size == 0 || p->GetSize() < size) return std::nullopt;
    auto m = core::decode(Bytes(p, size));
    if (!m) return std::nullopt;
    return std::make_pair(*m, size);
}

}  // namespace

uint32_t EncodedSize(uint8_t kind) {
    switch (static_cast<core::Kind>(kind)) {
    case core::Kind::ForwardScout:
        return static_cast<uint32_t>(core::encode(core::ForwardScout{}).size());
    case core::Kind::BackwardScout:
        return static_cast<uint32_t>(core::encode(core::BackwardScout{}).size());
    case core::Kind::Swarm:
        return static_cast<uint32_t>(core::encode(core::Swarm{}).size());
    case core::Kind::Data:
        return static_cast<uint32_t>(core::encode(core::DataHeader{}).size());
    case core::Kind::Beacon:
        return static_cast<uint32_t>(core::encode(core::Beacon{}).size());
    }
    return 0;
}

Ptr<Packet> MakeControlPacket(const core::Message& m, Ptr<const Packet> payload) {
    const std::vector<uint8_t> bytes = core::encode(m);
    Ptr<Packet> p = Create<Packet>(bytes.data(), static_cast<uint32_t>(bytes.size()));
    if (payload) p->AddAtEnd(payload);
    return p;
}

std::optional<ControlPacket> DecodeControlPacket(Ptr<const Packet> p) {
    auto front = DecodeFront(p);
    if (!front || std::holds_alternative<core::DataHeader>(front->first)) return std::nullopt;
    const auto& [message, size] = *front;
    const uint32_t rest = p->GetSize() - size;
    ControlPacket out{message, nullptr};
    if (rest > 0) {
        // only a forward scout carries something after it: its event
        if (!std::holds_alternative<core::ForwardScout>(message)) return std::nullopt;
        out.payload = p->CreateFragment(size, rest);
    }
    return out;
}

Ptr<Packet> AddDataHeader(Ptr<const Packet> payload, const core::DataHeader& h) {
    return MakeControlPacket(h, payload);
}

std::optional<core::DataHeader> PeekDataHeader(Ptr<const Packet> p) {
    auto front = DecodeFront(p);
    if (!front) return std::nullopt;
    if (const auto* h = std::get_if<core::DataHeader>(&front->first)) return *h;
    return std::nullopt;
}

Ptr<Packet> RemoveDataHeader(Ptr<const Packet> p) {
    const uint32_t size = EncodedSize(static_cast<uint8_t>(core::Kind::Data));
    return p->CreateFragment(size, p->GetSize() - size);
}

}  // namespace beesensor
}  // namespace ns3
