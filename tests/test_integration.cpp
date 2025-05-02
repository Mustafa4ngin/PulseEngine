#include "test_framework.hpp"
#include "pulse/core/event.hpp"
#include "pulse/core/schema.hpp"
#include "pulse/buffer/ring_buffer.hpp"
#include "pulse/router/topic_router.hpp"
#include "pulse/router/content_router.hpp"
#include "pulse/window/tumbling_window.hpp"
#include "pulse/aggregator/aggregator.hpp"
#include "pulse/aggregator/hyperloglog.hpp"
#include "pulse/pattern/pattern_matcher.hpp"
#include "pulse/state/state_store.hpp"
#include "pulse/timer/timer_wheel.hpp"
#include "pulse/buffer/spsc_queue.hpp"
#include "pulse/codec/encoder.hpp"
#include "pulse/codec/decoder.hpp"
#include "pulse/pipeline/pipeline.hpp"

using namespace pulse;

TEST_CASE(integ_buffer_to_window) {
    RingBuffer rb(100);
    for (int i = 0; i < 50; i++) {
        Event e("metric", i * 100);
        e.set_double("value", static_cast<double>(i));
        rb.push(std::move(e));
    }

    int windows_closed = 0;
    TumblingWindow tw(1000, [&](const std::vector<Event>& evts, Timestamp, Timestamp) {
        windows_closed++;
        ASSERT_GT(evts.size(), (size_t)0);
    });

    auto drained = rb.drain(100);
    for (const auto& e : drained) {
        tw.add(e);
    }
    tw.flush();
    ASSERT_GT(windows_closed, 0);
}

TEST_CASE(integ_router_to_aggregator) {
    TopicRouter router;
    Aggregator agg;

    router.subscribe("metrics.cpu", [&](const Event& e) {
        agg.add(e.get_double("value"));
    });

    for (int i = 0; i < 100; i++) {
        Event e("metric", i);
        e.set_double("value", static_cast<double>(i));
        router.publish("metrics.cpu", e);
    }

    ASSERT_EQ(agg.count(), (uint64_t)100);
    ASSERT_NEAR(agg.mean(), 49.5, 1e-6);
}

TEST_CASE(integ_pipeline_with_schema_validation) {
    Schema schema("sensor");
    schema.add_field("temp", FieldType::Double);
    schema.add_field("sensor_id", FieldType::String);

    int valid_count = 0;
    int invalid_count = 0;

    Pipeline p;
    p.filter([&](const Event& e) {
        auto r = e.validate(schema);
        if (r.is_err()) { invalid_count++; return false; }
        return true;
    }).filter([](const Event& e) {
        return e.get_double("temp") > 30.0;
    }).sink([&](const Event&) {
        valid_count++;
    });

    Event e1("sensor", 1); e1.set_double("temp", 35.0); e1.set_string("sensor_id", "s1");
    Event e2("sensor", 2); e2.set_double("temp", 25.0); e2.set_string("sensor_id", "s2");
    Event e3("sensor", 3); e3.set_string("temp", "not_a_number");
    Event e4("sensor", 4); e4.set_double("temp", 40.0); e4.set_string("sensor_id", "s3");

    p.process(e1);
    p.process(e2);
    p.process(e3);
    p.process(e4);

    ASSERT_EQ(valid_count, 2);
    ASSERT_EQ(invalid_count, 1);
}

TEST_CASE(integ_encode_buffer_decode) {
    RingBuffer rb(50);
    for (int i = 0; i < 10; i++) {
        Event e("log", i * 1000);
        e.set_int("level", i % 3);
        e.set_string("msg", "message_" + std::to_string(i));
        rb.push(std::move(e));
    }

    Encoder enc;
    auto events = rb.drain(100);
    for (const auto& e : events) {
        enc.encode_event(e);
    }

    Decoder dec(enc.data());
    int decoded = 0;
    while (!dec.at_end()) {
        auto r = dec.decode_event();
        ASSERT_TRUE(r.is_ok());
        decoded++;
    }
    ASSERT_EQ(decoded, 10);
}

TEST_CASE(integ_pattern_with_state) {
    StateStore store;
    int alerts = 0;

    auto engine = PatternBuilder()
        .begin()
        .then(Predicate::field_eq("action", FieldValue(std::string("login_fail"))))
        .then(Predicate::field_eq("action", FieldValue(std::string("login_fail"))))
        .then(Predicate::field_eq("action", FieldValue(std::string("login_fail"))))
        .on_match([&](const std::vector<Event>& evts) {
            alerts++;
            if (!evts.empty() && evts[0].has_field("user")) {
                store.put(evts[0].get_string("user"),
                          FieldValue(int64_t(alerts)));
            }
        })
        .build();

    for (int i = 0; i < 5; i++) {
        Event e("auth", i * 100);
        e.set_string("action", "login_fail");
        e.set_string("user", "attacker");
        engine->process(e);
    }

    ASSERT_GT(alerts, 0);
    auto v = store.get("attacker");
    ASSERT_TRUE(v.has_value());
}

TEST_CASE(integ_content_router_to_hll) {
    ContentRouter router;
    HyperLogLog hll;

    router.add_route(
        Predicate::field_exists("user_id"),
        [&](const Event& e) {
            hll.add(e.get_string("user_id"));
        }
    );

    for (int i = 0; i < 200; i++) {
        Event e("visit", i);
        e.set_string("user_id", "user_" + std::to_string(i % 50));
        router.evaluate(e);
    }

    double est = hll.estimate();
    ASSERT_GT(est, 30.0);
    ASSERT_LT(est, 70.0);
}

TEST_CASE(integ_timer_driven_window) {
    TimerWheel tw(256, 1);
    int window_count = 0;

    TumblingWindow window(1000,
        [&](const std::vector<Event>& evts, Timestamp, Timestamp) {
            window_count++;
            (void)evts;
        });

    tw.schedule_recurring(1000, [&](TimerId) {
        window.advance_time(tw.current_time());
    });

    for (int i = 0; i < 50; i++) {
        Event e("tick", i * 100);
        window.add(e);
        tw.advance(i * 100);
    }

    tw.advance(6000);
    window.flush();
    ASSERT_GT(window_count, 0);
}

TEST_CASE(integ_full_pipeline_flow) {
    Aggregator cpu_agg;
    int alert_count = 0;

    auto pipeline = PipelineBuilder("monitoring")
        .filter([](const Event& e) {
            return e.event_type() == "metric" && e.has_field("cpu");
        })
        .map([](const Event& e) {
            Event out = e.clone();
            out.set_bool("processed", true);
            return out;
        })
        .sink([&](const Event& e) {
            double cpu = e.get_double("cpu");
            cpu_agg.add(cpu);
            if (cpu > 90.0) alert_count++;
        })
        .build();

    for (int i = 0; i < 100; i++) {
        Event e("metric", i * 1000);
        e.set_double("cpu", 50.0 + (i % 20) * 3.0);
        pipeline.process(e);
    }

    ASSERT_EQ(cpu_agg.count(), (uint64_t)100);
    ASSERT_GT(cpu_agg.mean(), 50.0);
    ASSERT_GE(alert_count, 0);
}

TEST_CASE(integ_schema_registry_multi_type) {
    SchemaRegistry registry;

    Schema click_schema("click");
    click_schema.add_field("x", FieldType::Int64);
    click_schema.add_field("y", FieldType::Int64);
    registry.register_schema("click", click_schema);

    Schema purchase_schema("purchase");
    purchase_schema.add_field("amount", FieldType::Double);
    purchase_schema.add_field("item", FieldType::String);
    registry.register_schema("purchase", purchase_schema);

    Event e1 = EventBuilder("click", 100).with_int("x", 10).with_int("y", 20).build();
    Event e2 = EventBuilder("purchase", 200).with_double("amount", 49.99).with_string("item", "book").build();

    ASSERT_TRUE(e1.validate(registry.get_schema("click")).is_ok());
    ASSERT_TRUE(e2.validate(registry.get_schema("purchase")).is_ok());
    ASSERT_TRUE(e1.validate(registry.get_schema("purchase")).is_err());
}

TEST_CASE(integ_spsc_producer_consumer) {
    SPSCQueue queue(64);
    std::vector<int64_t> consumed;

    for (int i = 0; i < 30; i++) {
        Event e("data", i);
        e.set_int("seq", i);
        queue.try_push(std::move(e));
    }

    while (auto e = queue.try_pop()) {
        consumed.push_back(e->get_int("seq"));
    }

    ASSERT_EQ(consumed.size(), (size_t)30);
    for (int i = 0; i < 30; i++) {
        ASSERT_EQ(consumed[i], (int64_t)i);
    }
}

RUN_ALL_TESTS()