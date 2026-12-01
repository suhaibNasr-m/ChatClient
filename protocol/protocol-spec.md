# Wire Protocol Contract v1: Multi-User TCP Chat System

**Status**: Phase 1 design contract | **Applies to**: `ChatServer` and `ChatClient`

This is the canonical wire contract. Both repositories ship an identical copy as
`protocol/protocol-spec.md`. If the contract changes, both implementations and both copies
change in the same increment and compatibility is re-verified.

## 1. Transport

- TCP over IPv4, one connection per client window.
- Default server port `5000`; the operator may choose another port.
- The server binds one concrete local IPv4 address discovered at runtime. `0.0.0.0` is never
  the selected bind address.
- All application messages are UTF-8 JSON objects carried inside length-prefixed frames.
- There is no HTTP, WebSocket, TLS, compression, or application-level encryption layer.

## 2. Frame Format

```text
+----------------+--------------------------------------+
| length (4 B)   | payload (length bytes)               |
| big endian     | UTF-8 JSON object                    |
+----------------+--------------------------------------+
```

| Field | Size | Encoding | Meaning |
|-------|------|----------|---------|
| `length` | 4 bytes | Unsigned 32-bit, network byte order (big endian) | Exact payload size in bytes |
| `payload` | `length` bytes | UTF-8 JSON object | One protocol message |

Rules:

- `length` MUST be in `1 .. maxFrameBytes`.
- `maxFrameBytes` bounds **`length`**, i.e. the UTF-8 JSON payload bytes, and **excludes** the
  4-byte length header. A payload exactly at `maxFrameBytes` is valid; one byte above is
  refused.
- `maxFrameBytes` defaults to **16 MiB** (`16,777,216` bytes). It may be overridden at process
  start with the environment variable `CHAT_MAX_FRAME_BYTES`, a positive decimal integer that
  fits the 32-bit length field (`1 .. 4,294,967,295`). The same default applies to both
  applications; the override is per process. An unset value uses the default. A non-numeric,
  zero, negative, or overflowing value is a startup configuration error: print a clear error and
  exit nonzero; never silently fall back.
- The receiver MUST validate `length` **before** allocating payload memory.
- The payload MUST be a JSON object with a string `type`. Arrays, scalars, invalid UTF-8, and
  invalid JSON are protocol violations.
- TCP is a byte stream: a frame may be split across many `recv()` calls, and several frames may
  arrive in one `recv()`. Implementations read exactly the header, then exactly `length` bytes,
  and repeat. Writers loop until every byte is sent and tolerate `EINTR`.
- Writers MUST NOT rely on `send()` accepting the whole frame at once, and MUST NOT send one
  frame from two threads without serialization. Each implementation serializes writes per
  socket.
- `SIGPIPE` MUST be ignored (or suppressed with `MSG_NOSIGNAL`) so a vanished peer is reported
  as a socket error, not a process termination.

### Example

The message

```json
{"type":"HELLO","username":"Youssef"}
```

is 37 bytes of payload and is transmitted as:

```text
00 00 00 25  7B 22 74 79 70 65 22 3A 22 48 45 4C 4C 4F 22 2C ...
```

The receiver MUST accept any valid JSON spelling whose payload length matches the header; it
MUST NOT require a particular key order or whitespace.

## 3. Size Policy

- There is no short application-level message limit such as 1 KB or 4 KB.
- The ceiling exists to bound memory, not to restrict conversation. A message whose encoded
  payload fits within the ceiling MUST be deliverable intact, even when much larger than a TCP
  packet.
- **Sender side**: the client checks the encoded payload before sending. If it exceeds the
  ceiling, the client transmits nothing, shows the exact local warning `Message Too Large`, and
  adds nothing to history.
- **Receiver side**: if a length header exceeds the ceiling, the receiver MUST NOT allocate or
  consume that payload. The server sends a best-effort
  `ERROR {code:"FRAME_TOO_LARGE"}` to the offender, logs the event, and closes only that
  connection. Other clients are unaffected. A client that receives an oversized frame from the
  server closes the connection and reports a connection failure/loss.
- Incomplete or malformed frames are handled safely: the offending connection is closed; the
  process stays alive and other connections continue.

## 4. Envelope

Every payload is one JSON object:

```json
{
  "type": "<MESSAGE_TYPE>",
  ...type-specific fields...
}
```

- `type` is required, is a string, and is case-sensitive.
- Unknown `type` values are a protocol violation in v1.
- Unknown extra fields are ignored.
- Field names are case-sensitive.
- The protocol is stateless per frame except for the per-connection handshake and registration
  state. No sequence numbers, acknowledgements, retries, or persistence exist at this layer.

## 5. Message Catalog

### 5.1 `HELLO` — client → server

Requests registration. MUST be the first application message on a connection.

```json
{"type":"HELLO","username":"Youssef"}
```

| Field | Type | Required | Rules |
|-------|------|----------|-------|
| `username` | string | yes | Trimmed by the server; 1–128 UTF-8 bytes after trim; no control characters |

Server handling:

1. Trim leading/trailing ASCII whitespace.
2. Reject empty, control-containing, or over-long names with `ERROR USERNAME_INVALID` and close.
3. Atomically check the Unicode case-folded name table after trimming.
4. If taken, send `ERROR USERNAME_TAKEN` and close.
5. If free, reserve the name, send `HELLO_OK`, then broadcast `JOIN` to **other** registered
   clients.

A connection that sends anything other than `HELLO` first is closed with
`ERROR PROTOCOL_ERROR`.

### 5.2 `HELLO_OK` — server → client

```json
{"type":"HELLO_OK","username":"Youssef"}
```

Confirms registration. `username` is the server's canonical trimmed spelling. This is the only
message that moves the client into the connected state. The server does not send the new
participant its own `JOIN` notice.

### 5.3 `CHAT` — client → server and server → client

Client submission:

```json
{"type":"CHAT","username":"Youssef","message":"Hello everyone!"}
```

Server delivery to a peer:

```json
{"type":"CHAT","username":"Youssef","message":"Hello everyone!"}
```

| Field | Type | Required | Rules |
|-------|------|----------|-------|
| `username` | string | yes | MUST match the registered identity case-insensitively; the server stamps/broadcasts the canonical registered name |
| `message` | string | yes | Non-empty UTF-8 text; encoded payload must fit the ceiling |

Server handling:

- A `CHAT` before successful registration is a protocol violation.
- A name mismatch is a protocol violation (`ERROR PROTOCOL_ERROR`, connection closed).
- The server uses its registered identity as the authoritative author name.
- The server broadcasts the frame to every **other** registered client and **never** to the
  sender. The sender displays its own line locally exactly once.
- An empty `message` is a protocol violation.
- The server MUST NOT hold the global registry lock during blocking sends.
- The server logs broadcast activity (event + author + payload size, not necessarily the body).

### 5.4 `JOIN` — server → client

```json
{"type":"JOIN","username":"Youssef"}
```

Sent to already-registered clients after another participant completes registration. Never sent
to the participant who joined. Not sent before `HELLO_OK`.

### 5.5 `LEAVE` — server → client

```json
{"type":"LEAVE","username":"Youssef"}
```

Sent to remaining registered clients when a **registered** participant disconnects, is closed
for a protocol violation, or otherwise leaves. It is not sent for a connection that never
completed `HELLO` registration, and it is not sent during server shutdown (see §5.7).

### 5.6 `ERROR` — server → client

```json
{"type":"ERROR","code":"USERNAME_TAKEN","message":"Username already taken"}
```

| Field | Type | Required | Rules |
|-------|------|----------|-------|
| `code` | string | yes | One of the codes in §6 |
| `message` | string | yes | Diagnostic text; UI maps by `code`, not this text |

After sending an `ERROR`, the server closes that connection. The client maps the code to its
user-facing result and does not display the diagnostic text.

### 5.7 `SERVER_SHUTDOWN` — server → client

```json
{"type":"SERVER_SHUTDOWN","message":"Server is shutting down"}
```

Best-effort notification sent to every registered client during an operator-initiated stop.
The server then shuts down and closes the sockets. This is **not** a `LEAVE`; no LEAVE notices
are broadcast during shutdown. The client must treat it as an announced shutdown: show
`Server Disconnected`, disable sending, make **zero** automatic reconnection attempts, and offer
a manual Reconnect.

## 6. Error Codes

| Code | Trigger | Connection outcome | Client-facing result |
|------|---------|--------------------|----------------------|
| `USERNAME_TAKEN` | Folded name already reserved | Close | `Username Already Taken` |
| `USERNAME_INVALID` | Empty after trim, control characters, or > 128 UTF-8 bytes | Close | `Connection Failed` |
| `FRAME_TOO_LARGE` | Declared payload length (`length`) exceeds the ceiling | Close | `Connection Failed` / `Connection Lost` |
| `PROTOCOL_ERROR` | Malformed/wrong-type JSON, unknown type, wrong order, empty chat, second `HELLO`, `CHAT` before `HELLO`, or `CHAT.username` mismatch | Close | `Connection Failed` / `Connection Lost` |
| `INTERNAL_ERROR` | Unexpected failure serving the connection | Close | `Connection Failed` / `Connection Lost` |

All non-`USERNAME_TAKEN` failures collapse to `Connection Failed` (before a session exists) or
`Connection Lost` (after a session existed), per FR-035. Low-level details belong in
`server.log`/console only.

## 7. Connection Handshake

```text
Client                                   Server
  |                                         |
  | --------- TCP connect -----------------> |
  |                                         | accept, start handler
  | --------- HELLO {username} -----------> |
  |                                         | trim + validate + reserve atomically
  | <-------- HELLO_OK {canonical} -------- |  (success)
  |                                         | broadcast JOIN to other clients
  | <=========== chat traffic ============> |
```

Failure paths:

```text
  | --------- HELLO {username} -----------> |
  | <-------- ERROR USERNAME_TAKEN -------- |  close
  | <-------- ERROR USERNAME_INVALID ------ |  close
  | <-------- ERROR PROTOCOL_ERROR -------- |  close (wrong first message / bad frame)
```

There is no authentication, password, cookie, or persistent session. Registration reserves the
name only for the life of this TCP connection. The client MUST NOT consider itself connected
until `HELLO_OK` arrives.

Manual reconnect after a rejection repeats the handshake with a new name on a new connection;
the client returns to its pre-filled connection form for this.

## 8. Message Flow and Delivery Guarantees

For one sender connection:

1. The handler thread reads frames in order.
2. Each valid `CHAT` is broadcast to peers in that order.
3. Per-socket writes are serialized, so peers observe that sender's messages in send order.

Resulting guarantees:

- **No echo**: the sender never receives its own `CHAT` from the server.
- **Exactly once locally**: the sender appends one local history entry when it sends.
- **No duplicate server copies** for a single valid `CHAT`.
- **Per-sender ordering** is preserved; cross-sender ordering is not globally defined.
- **No server persistence or replay**: a client that joins later receives only frames sent
  after its `HELLO_OK`. A server stop ends the server-side conversation permanently; nothing
  is stored or replayed after a stop or application restart. A client window may keep chat
  entries it already received visible in a frozen, read-only state after a loss or announced
  shutdown; that is local display state only, is never sent to another participant, and is
  never replayed into a later session.
- **Single room**: every registered client is a member of the same conversation.

## 9. Presence Semantics

| Event | Server action |
|-------|---------------|
| Registration succeeds | Send `HELLO_OK` to the new client; broadcast `JOIN` to other registered clients |
| Registered client disconnects | Release the name; broadcast `LEAVE` to remaining registered clients |
| Unregistered client disconnects | Close silently; no LEAVE; release nothing |
| Duplicate name rejected | Send ERROR and close; no JOIN, no LEAVE |
| Server shutdown | Send `SERVER_SHUTDOWN` to registered clients; no LEAVE notices |

A name becomes available for reuse as soon as its owner is removed from the registry on
disconnect.

## 10. Shutdown Contract

On operator Stop, the server:

1. Stops accepting new connections.
2. Sends `SERVER_SHUTDOWN` to registered clients (best effort).
3. Calls `shutdown()` on client sockets to unblock readers, then closes them under single
   ownership.
4. Joins handler threads and releases the registry/name table.
5. Closes the listening socket and becomes restartable.

The client MUST detect the announced shutdown without waiting for a generic read error, show
`Server Disconnected`, stop sending, and not auto-reconnect. If the server disappears without
`SERVER_SHUTDOWN`, that is an unexpected loss and follows the reconnect contract below.

## 11. Reconnection Contract (client behavior)

- **Trigger**: only an unexpected loss of an established connection.
- **Automatic attempts**: `CHAT_RECONNECT_MAX_ATTEMPTS` at client startup, integer 1–3,
  default 3 (environment setting overrides the compiled default; invalid values are startup
  errors with nonzero exit). Attempts are ≈2 s apart, with a 3 s connect timeout per attempt
  and a total budget of at most 15 s including delays. The UI derives its `n/max` display from
  the effective policy.
- **After exhaustion**: remain alive, show a manual Reconnect, and stop retrying.
- **Suppressed**: deliberate user disconnect and announced `SERVER_SHUTDOWN` (zero automatic
  attempts).
- **Reuse**: the last name, address, and port; the name is re-validated by the server.
- **Name rejected on reconnect**: return to the pre-filled connection form, show
  `Username Already Taken`, and allow a new name without restarting the client.
- **Resource rule**: close the prior socket before each attempt; never run two active sockets
  or two worker threads for one window.

The wire protocol itself does not carry session identifiers, so a reconnect is always a brand
new connection and a brand new registration.

## 12. Invalid Input Handling

| Condition | Receiver action |
|-----------|-----------------|
| `length == 0` | `ERROR PROTOCOL_ERROR` (best effort) + close |
| `length > maxFrameBytes` | `ERROR FRAME_TOO_LARGE` (best effort) + close; no large allocation |
| Header/payload truncated then peer closes | Close; log incomplete frame; no crash |
| Invalid JSON / non-object JSON | `ERROR PROTOCOL_ERROR` + close |
| Missing/non-string `type` | `ERROR PROTOCOL_ERROR` + close |
| Unknown `type` | `ERROR PROTOCOL_ERROR` + close |
| Wrong field type | `ERROR PROTOCOL_ERROR` + close |
| Message before `HELLO` | `ERROR PROTOCOL_ERROR` + close |
| Second `HELLO` after registration | `ERROR PROTOCOL_ERROR` + close |
| Empty `CHAT.message` | `ERROR PROTOCOL_ERROR` + close |
| `CHAT.username` mismatch | `ERROR PROTOCOL_ERROR` + close |
| Send/recv returns error | Close offender; log errno; other connections continue |

A malformed frame from one client MUST NOT terminate the server or affect other clients.

## 13. Compatibility and Change Policy

- This document defines v1; both `protocol/protocol-spec.md` copies must be byte-identical to
  this document and to each other.
- Both `protocol/Protocol.hpp` and `Protocol.cpp` are duplicated between repositories and must
  remain byte-identical. Verify with `diff -ru` on the two protocol directories; any output is a
  failure. Also build each repo independently.
- Any change to the frame layout, message set, field rules, error codes, size policy, or
  presence/shutdown semantics is a protocol change and MUST be applied to both repositories,
  both spec copies, and both applications in the same increment, followed by re-verification.
- Message types may not be invented ad hoc. Adding a type requires documenting it here first.
- A peer that does not understand a new required field/type is not required to interoperate
  across versions; v1 has no negotiation.
