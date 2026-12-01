# ChatClient

## Overview
ChatClient is the participant desktop application for the Multi-User TCP Chat System. It connects to ChatServer over native POSIX TCP sockets and provides a single-window Qt Widgets chat UI.

## Architecture
- `src/network/` — single background network worker, blocking POSIX socket I/O, reconnect/session facade.
- `src/gui/` — single-window connection/chat UI.
- `src/models/` — display event model for chat/presence/system entries.
- `protocol/` — duplicated wire protocol module and protocol spec, kept identical to ChatServer.

## Technology Stack
- C++20, GCC/G++, CMake + Ninja
- Qt 6 Widgets/Core/Gui/Network (`QNetworkInterface` not required for client)
- Native POSIX TCP sockets and pthreads
- nlohmann/json for protocol payload encoding/decoding

## Requirements
- Fedora Linux target (verified on Arch Linux host during development)
- Qt 6, CMake >= 3.20, Ninja, G++, nlohmann/json, Git

## Installation
Install dependencies before building. Do not install system packages without approval.

Fedora:
```bash
sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel nlohmann-json-devel git
```

## Build
```bash
cmake -S . -B build -G Ninja
cmake --build build
```

## Run
```bash
./build/ChatClient
```

Optional startup configuration:
- `CHAT_MAX_FRAME_BYTES` — positive decimal integer payload ceiling (default 16777216). Invalid values are startup errors.
- `CHAT_RECONNECT_MAX_ATTEMPTS` — integer 1..3, default 3. Environment setting overrides the compiled default. Invalid values are startup errors.

## GUI Usage
Single window with connection form and chat view. After successful registration the window switches to chat. Connect is enabled when the form is valid; sending is enabled only while connected.

## Networking
- Native POSIX TCP sockets only.
- 4-byte big-endian length-prefixed UTF-8 JSON frames.
- Manual Connect and manual Reconnect use a 10 s connect timeout; automatic reconnect attempts use 3 s.
- Client checks encoded payload ceiling before sending.

## Protocol
See `protocol/protocol-spec.md`. The protocol directory must remain byte-identical to ChatServer's protocol directory.

## Multithreading
- Exactly one long-lived background network worker thread per client window.
- GUI thread never performs blocking network I/O.
- Worker communicates with GUI through Qt signals/slots.

## Synchronization
- Socket I/O is owned by the worker thread.
- Session state exposed to GUI is synchronized through Qt signal/slot boundaries and worker-owned state.
- No duplicate active sockets or duplicate networking threads are created.

## Error Handling
- Pre-session failures: `Connection Failed`, except `Username Already Taken`.
- Unexpected established-session loss: `Connection Lost`.
- Announced server shutdown: `Server Disconnected`.
- Low-level diagnostics go to development console (`qWarning`/stderr), never normal UI text.

## Reconnection Behavior
- Automatic reconnect only on unexpected loss.
- Default 3 attempts, configurable 1..3 via `CHAT_RECONNECT_MAX_ATTEMPTS`; ~2 s delay, 3 s per-attempt timeout, total budget <= 15 s.
- No automatic reconnect on deliberate disconnect or announced server shutdown.
- Manual Reconnect reuses last name/address/port; taken name returns to pre-filled form.

## Theme Usage
Dark theme loaded from `resources/styles/client.qss`. Own/peer messages and join/leave notices are visually distinct.

## Testing
Manual scenario-based testing per project quickstart: connect/chat, presence, loss/reconnect, shutdown, wire checks, and LAN procedure.

## LAN Usage
Enter the server's LAN IPv4 address and port. Ensure the server host firewall allows the selected TCP port; never disable the firewall.
