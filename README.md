# Kairn

Kopia Backup & Restore Manager for Omarchy and Linux, built with C++17, Qt6 Quick (QML), and CMake.

## Building & Testing

```bash
./bin/build
./bin/test
```

## Architecture

- `kairn_engine`: Core-only headless engine (`Qt6::Core`, `Qt6::Network`, `Qt6::DBus`) — zero GUI dependencies.
- `kairn-helper`: Privileged/user JSON-RPC 2.0 broker linking only `kairn_engine`.
- `kairn_ui` / `kairn`: Live-themed Omarchy Qt Quick GUI + headless CLI (`kairn status --json`).
