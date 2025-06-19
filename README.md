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

## Quick Example

```cpp
#include "pulse/pulse.hpp"

int main() {
    using namespace pulse;

    // Build a monitoring pipeline
    auto pipeline = PipelineBuilder("monitor")
        .filter([](const Event& e) { return e.has_field("cpu"); })
        .filter([](const Event& e) { return e.get_double("cpu") > 80.0; })
        .sink([](const Event& e) {
            std::cout << "ALERT: CPU " << e.get_double("cpu") << "%" << std::endl;
        })
        .build();

    // Feed events
    for (int i = 0; i < 100; i++) {
        Event e("metric", i * 1000);
        e.set_double("cpu", 50.0 + (i % 20) * 3.0);
        pipeline.process(e);
    }
}
```

## Project Structure

```
include/pulse/   — public headers (one subdirectory per module)
  core/          — Event, Schema, FieldValue, Result<T>, Config
  buffer/        — RingBuffer, SPSCQueue
  router/        — TopicRouter (trie), ContentRouter (predicates)
  window/        — TumblingWindow, SlidingWindow, SessionWindow
  aggregator/    — Aggregator (Welford), TDigest, HyperLogLog
  pattern/       — NFAEngine, PatternMatcher, PatternBuilder
  state/         — LRUCache<K,V>, StateStore
  timer/         — TimerWheel
  codec/         — Encoder, Decoder (binary, varint, zigzag)
  pipeline/      — Operator, Pipeline, PipelineBuilder
src/             — implementation files
tests/           — 19 test executables, 291 tests
environment/     — Dockerfile (gcc:13.3)
```

## License

MIT