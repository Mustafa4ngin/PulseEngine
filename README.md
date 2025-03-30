# PulseEngine

A high-performance, real-time event processing engine written in C++17.

PulseEngine provides a composable pipeline for ingesting, routing, windowing,
aggregating, and pattern-matching over continuous event streams. It is designed
as an embedded library — link it into your application and build streaming
analytics without external dependencies.

## Features

- **Typed Event Model** — events carry typed fields (int64, double, string, bool, bytes) with schema validation
- **Ring Buffer & Lock-Free Queue** — bounded, allocation-free transport between producers and consumers
- **Topic & Content Routing** — trie-based topic matching with wildcards and predicate-based content filtering
- **Window Operators** — tumbling, sliding, and session windows with configurable policies
- **Aggregation Engine** — sum, avg, min, max, count, plus T-Digest percentiles and HyperLogLog cardinality
- **Complex Event Processing** — NFA-based pattern matcher for detecting event sequences, conjunctions, and negations
- **State Store** — key-value store with TTL support and LRU eviction
- **Hierarchical Timer Wheel** — O(1) timeout scheduling for windows, sessions, and TTL expiry
- **Binary Codec** — compact, schema-aware serialization with variable-length integer encoding
- **Pipeline Builder** — fluent API to compose source → filter → window → aggregate → sink chains

## Building

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

## Running Tests

```bash
cd build
ctest --output-on-failure
```

## Project Structure

```
include/pulse/   — public headers (one subdirectory per module)
src/             — implementation files
tests/           — per-module test executables
environment/     — Dockerfile for reproducible builds
```

## License

MIT