/* proto.h: the frame and op codes of the plug-in protocol (implementation
   plan doc 07 §1, §3). Bodies are Protocol Buffers messages generated from
   vdb.proto and daemon.proto (D-81); this file only adds the op code and the frame. It must
   match the protocol packages of vdb-mysql-storage and vdb-mysql-daemon. */
#ifndef VDB_COMMON_PROTO_H
#define VDB_COMMON_PROTO_H

#include <cstdint>
#include <string>
#include <string_view>

#include "daemon.pb.h"
#include "vdb.pb.h"

namespace vdb_proto {

/* The protocol version this library speaks. */
inline constexpr uint32_t kVersion = 3;
/* The largest body accepted: 64 MiB. */
inline constexpr uint32_t kMaxBody = 64u << 20;

/* The op code of a frame. A scoped enum, so only a named op can be sent;
   `using enum` keeps the short names (vdb_proto::OP_HELLO). The values are
   the wire format and never change. */
enum class Op : uint8_t {
  OP_HELLO = 0x01,
  OP_TABLE_OPEN = 0x10,
  OP_STMT_BEGIN = 0x11,
  OP_STMT_END = 0x12,
  OP_STMT_ROLLBACK = 0x13,
  OP_COMMIT = 0x14,
  OP_ROLLBACK = 0x15,
  OP_SAVEPOINT = 0x16,
  OP_ROLLBACK_TO = 0x17,
  OP_RELEASE = 0x18,
  OP_SNAPSHOT = 0x19,
  OP_SCAN_OPEN = 0x20,
  OP_SCAN_NEXT = 0x21,
  OP_SCAN_CLOSE = 0x22,
  OP_LOOKUP = 0x23,
  OP_LOOKUP_NEXT = 0x24,
  OP_COUNT = 0x25,
  OP_STATS = 0x26,
  OP_UNLOCK = 0x27,
  OP_INSERT = 0x30,
  OP_INSERT_BATCH = 0x31,
  OP_UPDATE = 0x32,
  OP_DELETE = 0x33,
  OP_AUTO_INCREMENT = 0x34,
  OP_TRUNCATE = 0x35,
  OP_DELETE_ALL = 0x36,
  OP_UPDATE_BATCH = 0x37,
  OP_DELETE_BATCH = 0x38,
  OP_CATALOG = 0x40,
  OP_ALTER = 0x41,
  OP_ALTER_ROWS = 0x42,
  OP_ALTER_PUT = 0x43,
  OP_SESSION_END = 0x50,
  OP_KILL = 0x51,
  OP_AUTH_BEGIN = 0x60,
  OP_AUTH_ANSWER = 0x61,
  OP_AUTH_PASS = 0x62,
  OP_AUTH_ABORT = 0x63,
  OP_REWRITE = 0x70,
  OP_PING = 0x71,
  OP_DDL_CAPTURED = 0x72,
  OP_EVENT = 0x73,
  OP_QUERY_RECEIVED = 0x74,
  OP_CONNECT = 0x75,
  OP_IMAGES_NEEDED = 0xFD,
  OP_WAITING = 0xFE,
  OP_ERROR = 0xFF,
};
using enum Op;

inline constexpr uint8_t kReplyBit = 0x80;

/* Whether a frame's op is the reply to a request with op (the request's op
   with kReplyBit set). */
constexpr bool is_reply_to(Op got, Op req) {
  return static_cast<uint8_t>(got) == (static_cast<uint8_t>(req) | kReplyBit);
}

/* Error codes: the core's (types.ErrorCode) and the protocol's. */
enum class Code : uint32_t {
  E_DUPLICATE_KEY = 1,
  E_NO_REFERENCED_ROW = 2,
  E_ROW_IS_REFERENCED = 3,
  E_FK_DEPTH = 4,
  E_LOCK_WAIT_TIMEOUT = 5,
  E_DEADLOCK = 6,
  E_DELTA_FULL = 7,
  E_LOCK_MEMORY = 8,
  E_REFUSED = 9,
  E_SOURCE = 10,
  E_KILLED = 11,
  E_INTERNAL = 12,
  E_PROTOCOL = 1000,
  E_VERSION = 1001,
  E_UNAVAILABLE = 1002,
};
using enum Code;

/* Whether an error code is the protocol's own (the connection is then unusable). */
constexpr bool is_protocol_error(uint32_t code) { return code >= static_cast<uint32_t>(E_PROTOCOL); }

/* Write one frame to fd: op, little-endian length, body. Returns false on
   any write error. */
bool write_frame(int fd, Op op, const std::string &body);

/* Read one frame from fd. Returns false on any read error or oversize body.
 *op is whatever byte arrived; the caller checks it is one it expects. */
bool read_frame(int fd, Op *op, std::string *body);

/* The text-value encoding of keys and Source keys: per value a 4-byte
   little-endian length (0xFFFFFFFF for NULL) and the bytes. */
void put_value(std::string *out, std::string_view v);
void put_null(std::string *out);

}  // namespace vdb_proto

#endif
