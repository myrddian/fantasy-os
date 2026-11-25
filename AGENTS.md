# CONS-32

CONS-32 is the hardware and simulation project within fantasy-system. Start with [README.md](README.md) and the specifications under `spec/`.

- Write the hardware reference model in C17 using explicit fixed-width state and deterministic clock transitions.
- Keep machine control and host transports in Odin behind the versioned C ABI. Keep protocol details out of hardware code.
- Update the specification and tests when observable instruction or timing semantics change. Run `make test` from the repository root.
- Record the exact source and licensing terms before incorporating outside code. See [source provenance](docs/provenance/sources.md).
