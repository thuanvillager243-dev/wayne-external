#include "test_support.hpp"
#include <features/misc/input_lifecycle.hpp>
#include <array>
#include <iostream>

int main()
{
    using namespace features::misc::input_lifecycle;
    using game::input_device;
    owned_control jump{{input_device::keyboard, 0x20, "SPACE"}, false};
    int sends{};
    bool accept = true;
    const auto send = [&](const game::input_binding& binding, const bool down) {
        ++sends;
        WAYNE_CHECK(binding.virtual_key == 0x20);
        return accept;
    };
    WAYNE_CHECK(transition(jump, true, send));
    WAYNE_CHECK(jump.pressed && sends == 1);
    WAYNE_CHECK(transition(jump, true, send) && sends == 1);
    accept = false;
    WAYNE_CHECK(!transition(jump, false, send));
    WAYNE_CHECK(jump.pressed && sends == 2);
    owned_control idle{{input_device::keyboard, 'W', "W"}, false};
    const std::array controls{&jump, &idle};
    WAYNE_CHECK(!discard_released(controls));
    WAYNE_CHECK(jump.pressed && jump.binding.virtual_key == 0x20);
    WAYNE_CHECK(!idle.binding && !idle.pressed);
    accept = true;
    WAYNE_CHECK(transition(jump, false, send));
    WAYNE_CHECK(!jump.pressed && sends == 3);
    WAYNE_CHECK(discard_released(controls));
    WAYNE_CHECK(!jump.binding && !idle.binding);
    WAYNE_CHECK(!transition(jump, true, send) && sends == 3);
    WAYNE_CHECK(transition(jump, false, send) && sends == 3);

    owned_control mouse{{input_device::mouse_secondary, 0, "MOUSE2"}, false};
    const auto pointer = [](const game::input_binding& binding, bool) {
        return binding.device == input_device::mouse_secondary;
    };
    WAYNE_CHECK(transition(mouse, true, pointer) && mouse.pressed);
    WAYNE_CHECK(transition(mouse, false, pointer) && !mouse.pressed);

    std::array<bool, 256> physical{};
    physical['W'] = true;
    int reads{};
    const auto physical_state = [&](const std::uint16_t key) {
        ++reads;
        return physical[key];
    };
    WAYNE_CHECK(activation_held('W', physical_state));
    WAYNE_CHECK(!activation_held('J', physical_state));
    physical['W'] = false;
    WAYNE_CHECK(!activation_held('W', physical_state));
    for (const int invalid : {-65536, -1, 0, 256, 65536})
        WAYNE_CHECK(!activation_held(invalid, physical_state));
    WAYNE_CHECK(reads == 3);
    std::cout << "input_lifecycle: release retry, ownership retention, idempotence, physical activation and invalid keys PASS\n";
}
