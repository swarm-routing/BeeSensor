// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// The packet codec between ns-3 packets and BeeSensor's core messages
// (core/beesensor-wire.h). The bytes on the air are the core's own encoding:
// versioned, little-endian, bounds-checked (golden rule 3); this file only
// moves them in and out of ns3::Packet, so a change to the wire is a change to
// core/ and its version byte, never here.
//
// Two framings:
//  - control (UDP on the protocol's port): one message, exactly its bytes. A
//    forward scout may carry a payload after it: the event it delivers to the
//    first sink it reaches (fidelity.md, Mechanisms: forward scout; [ZSAC13]
//    p. 3). Every other kind is exact, and a data header is never control.
//  - data (a forager): the core's DataHeader in front of the IP payload, so
//    the transport header behind it is untouched and delivered as sent.
// Byte tags (FlowMonitor's flow id) ride on the payload's bytes, so both
// framings keep them.
#ifndef BEESENSOR_HEADER_H
#define BEESENSOR_HEADER_H

#include "beesensor-wire.h"

#include "ns3/packet.h"
#include "ns3/ptr.h"

#include <cstdint>
#include <optional>

namespace ns3 {
namespace beesensor {

/// BeeSensor's simulator-free core (core/), from inside ns3::beesensor.
namespace core = ::beesensor::core;

/// Bytes of the encoded message of kind `kind` (core::Kind's byte), or 0 for
/// a kind the wire does not know.
uint32_t EncodedSize(uint8_t kind);

/// A control packet: `m`'s bytes, then `payload` when given (a forward
/// scout's event; nullptr for none).
Ptr<Packet> MakeControlPacket(const core::Message& m, Ptr<const Packet> payload = nullptr);

/// A decoded control packet: the message and, for a forward scout, the event
/// behind it (nullptr when it carries none).
struct ControlPacket {
    core::Message message;
    Ptr<Packet> payload;
};

/// Reads a control packet; nullopt when it is malformed: a wrong version, an
/// unknown kind, too few bytes, a data header, or bytes after a message that
/// carries no payload.
std::optional<ControlPacket> DecodeControlPacket(Ptr<const Packet> p);

/// A data packet: `h`'s bytes in front of `payload` (an IP payload).
Ptr<Packet> AddDataHeader(Ptr<const Packet> payload, const core::DataHeader& h);

/// The data header at the front of `p`, or nullopt when `p` does not start
/// with one.
std::optional<core::DataHeader> PeekDataHeader(Ptr<const Packet> p);

/// `p` without the data header at its front (PeekDataHeader found one).
Ptr<Packet> RemoveDataHeader(Ptr<const Packet> p);

}  // namespace beesensor
}  // namespace ns3

#endif  // BEESENSOR_HEADER_H
