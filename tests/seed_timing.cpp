#include <simulation/seed_timing.hpp>
#include <simulation/seed_schedule.hpp>
#include <simulation/seed_evaluation.hpp>

#include "test_support.hpp"
#include <limits>

int main()
{
    using simulation::seed_timing::primary_ready;
    using simulation::seed_timing::select_tick;

    WAYNE_CHECK(select_tick(false, 9000, 120, 400) == 121);
    WAYNE_CHECK(select_tick(true, 9000, 120, 400) == 9000);
    WAYNE_CHECK(select_tick(false, -1, -1, 400) == 401);
    WAYNE_CHECK(select_tick(true, -1, 120, 400) == 401);
    WAYNE_CHECK(select_tick(false, -1, -1, -1) == -1);
    const auto network_seed_tick = select_tick(false, -1, 120, 400);
    const auto player_prediction_tick = 400;
    WAYNE_CHECK(network_seed_tick == 121);
    WAYNE_CHECK(primary_ready(399, 0.0f, player_prediction_tick));
    WAYNE_CHECK(!primary_ready(399, 0.0f, network_seed_tick));

    WAYNE_CHECK(primary_ready(100, 0.5f, 101));
    WAYNE_CHECK(primary_ready(101, 0.0f, 101));
    WAYNE_CHECK(!primary_ready(101, 0.5f, 101));
    WAYNE_CHECK(!primary_ready(102, 0.0f, 101));
    WAYNE_CHECK(!primary_ready(100, std::numeric_limits<float>::quiet_NaN(), 101));
    WAYNE_CHECK(!primary_ready(100, 0.0f, -1));
    using namespace std::chrono_literals;
    using simulation::seed_timing::within_delivery_deadline;
    WAYNE_CHECK(simulation::seed_timing::maximum_delivery_phase == 9375us);
    WAYNE_CHECK(within_delivery_deadline(9375000ns));
    WAYNE_CHECK(!within_delivery_deadline(9375001ns));
    WAYNE_CHECK(!within_delivery_deadline(-1ns));
    WAYNE_CHECK(!within_delivery_deadline(9300us + 100us));
    using simulation::seed_timing::fresh_decision;
    WAYNE_CHECK(fresh_decision(1ms, 100us, 2ms, 3ms));
    WAYNE_CHECK(!fresh_decision(5ms, 100us, 2ms, 3ms));
    WAYNE_CHECK(!fresh_decision(1ms, 1100us, 2ms, 3ms));
    WAYNE_CHECK(!fresh_decision(1ms, 100us, 6ms, 7ms));
    WAYNE_CHECK(!fresh_decision(1ms, 100us, 11ms, 15ms));
    WAYNE_CHECK(!fresh_decision(-1ms, 100us, 2ms, 3ms));
    WAYNE_CHECK(fresh_decision(100us, 100us, 9ms, 9375us));
    WAYNE_CHECK(!fresh_decision(100us, 100us, 9ms, 9376us));
    using simulation::seed_timing::fresh_network_decision;
    WAYNE_CHECK(!fresh_network_decision(1ms, 100us, 2ms, 3ms));
    WAYNE_CHECK(fresh_network_decision(1ms, 100us, 4ms, 5ms));
    WAYNE_CHECK(fresh_network_decision(1ms, 100us, 5ms, 9ms));
    WAYNE_CHECK(fresh_network_decision(1ms, 100us, 9ms, 9375us));
    WAYNE_CHECK(!fresh_network_decision(1ms, 100us, 9ms, 9376us));
    WAYNE_CHECK(!fresh_network_decision(5ms, 100us, 5ms, 8ms));
    WAYNE_CHECK(!fresh_network_decision(1ms, 1100us, 5ms, 8ms));
    WAYNE_CHECK(!fresh_network_decision(1ms, 100us, 9ms, 8ms));
    simulation::seed_timing::network_phase_window feedback{};
    WAYNE_CHECK(feedback.contains(6ms) && feedback.contains(9ms));
    feedback.observe(6ms.count() * 1000, -1);
    WAYNE_CHECK(feedback.minimum_us == 5000);
    feedback.observe(6ms.count() * 1000, -1);
    WAYNE_CHECK(feedback.minimum_us == 6500 && !feedback.contains(6ms));
    feedback.observe(9ms.count() * 1000, 1);
    feedback.observe(9ms.count() * 1000, 1);
    WAYNE_CHECK(feedback.maximum_us == 8500 && !feedback.contains(9ms));
    feedback.observe(7ms.count() * 1000, 0);
    WAYNE_CHECK(feedback.early_streak == 0 && feedback.late_streak == 0);
    simulation::seed_timing::network_phase_window slow{};
    slow.observe(5ms.count() * 1000, 1);
    slow.observe(5ms.count() * 1000, 1);
    WAYNE_CHECK(slow.minimum_us == 2500 && slow.maximum_us == 4500);
    simulation::seed_timing::network_phase_window fast{};
    fast.observe(9ms.count() * 1000, -1);
    fast.observe(9ms.count() * 1000, -1);
    WAYNE_CHECK(fast.minimum_us == 8375 && fast.maximum_us == 9375);
    for (int i = 0; i < 64; ++i) fast.observe(9ms.count() * 1000, -1);
    WAYNE_CHECK(fast.minimum_us == 8375 && fast.maximum_us == 9375);
    WAYNE_CHECK(fast.contains(9375us) && !fast.contains(9376us));
    fast.maximum_us = 14000;
    WAYNE_CHECK(!fast.contains(9376us));
    WAYNE_CHECK(select_tick(false, -1, std::numeric_limits<int>::max(), -1) == -1);
    WAYNE_CHECK(simulation::seed_schedule::poll_interval(false,true)==1000us);
    WAYNE_CHECK(simulation::seed_schedule::poll_interval(true,true)==500us);
    WAYNE_CHECK(simulation::seed_schedule::poll_interval(false,false)==2000us);
    using clock = std::chrono::steady_clock;
    using simulation::seed_timing::observe_phase;
    using simulation::seed_timing::current_phase;
    int phase_tick = -1;
    clock::time_point boundary{}, sampled_at{};
    const auto epoch = clock::time_point{100s};
    observe_phase(100, epoch, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(!current_phase(phase_tick, 100, boundary));
    observe_phase(100, epoch + 1ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(boundary == clock::time_point{});
    observe_phase(100, epoch + 15ms, phase_tick, boundary, sampled_at);
    observe_phase(101, epoch + 16ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(current_phase(phase_tick, 101, boundary));
    WAYNE_CHECK(!current_phase(phase_tick, 102, boundary));
    observe_phase(101, epoch + 18ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(boundary == epoch + 16ms);
    observe_phase(104, epoch + 60ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(!current_phase(phase_tick, 104, boundary));
    observe_phase(104, epoch + 75ms, phase_tick, boundary, sampled_at);
    observe_phase(105, epoch + 76ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(current_phase(phase_tick, 105, boundary));
    observe_phase(20, epoch + 80ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(!current_phase(phase_tick, 20, boundary));
    observe_phase(-1, epoch + 81ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(phase_tick == -1 && boundary == clock::time_point{});
    observe_phase(21, epoch + 96ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(!current_phase(phase_tick, 21, boundary));
    observe_phase(21, epoch + 111ms, phase_tick, boundary, sampled_at);
    observe_phase(22, epoch + 112ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(current_phase(phase_tick, 22, boundary));

    observe_phase(24, epoch + 113ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(current_phase(phase_tick, 24, boundary));
    observe_phase(26, epoch + 114ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(current_phase(phase_tick, 26, boundary));
    observe_phase(27, epoch + 130ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(!current_phase(phase_tick, 27, boundary));
    observe_phase(28, epoch + 131ms, phase_tick, boundary, sampled_at);
    WAYNE_CHECK(current_phase(phase_tick, 28, boundary));

    for (int mode = 0; mode < 3; ++mode) {
        const bool use_current = mode != 2, use_next = mode != 0;
        for (int values = 0; values < 4; ++values) {
            const bool a = (values & 1) != 0, b = (values & 2) != 0;
            int calls{};
            const auto result = simulation::seed_evaluation::required_pair(
                use_current, use_next, false, [&](bool next) { ++calls; return next ? b : a; });
            const bool expected = (!use_current || a) && (!use_next || b);
            WAYNE_CHECK(((!use_current || result.first) && (!use_next || result.second)) == expected);
            WAYNE_CHECK(calls == (mode == 1 && a ? 2 : 1));
        }
    }
    for (const bool hit : {false, true}) {
        int calls{};
        const auto result = simulation::seed_evaluation::required_pair(true, true, true,
            [&](bool) { ++calls; return hit; });
        WAYNE_CHECK(result.first == hit && result.second == hit && calls == 1);
    }
    struct vec { float x{}, y{}, z{}; };
    struct sample { int tick{}; vec hash_angles{}, direction_angles{}; };
    sample a{100, {10, 20, 0}, {10, 20, 0}}, b = a;
    WAYNE_CHECK(simulation::seed_evaluation::identical_ray(a, b));
    b.direction_angles.x += 0.001f;
    WAYNE_CHECK(!simulation::seed_evaluation::identical_ray(a, b));
    b = a; ++b.tick;
    WAYNE_CHECK(!simulation::seed_evaluation::identical_ray(a, b));
    b = a; b.hash_angles.y += 0.5f;
    WAYNE_CHECK(!simulation::seed_evaluation::identical_ray(a, b));
    std::cout << "seed_timing: phase lifecycle and equivalent ray short-circuit PASS\n";
    return 0;
}
