#include "test_support.hpp"
#include <core/input/manual_bindings.hpp>
#include <features/misc/input_lifecycle.hpp>

int main()
{
    using namespace game;
    config::game_controls controls{};
    WAYNE_CHECK(configured_binding(input_action::forward, controls).virtual_key == 'W');
    WAYNE_CHECK(configured_binding(input_action::back, controls).virtual_key == 'S');
    WAYNE_CHECK(configured_binding(input_action::left, controls).virtual_key == 'A');
    WAYNE_CHECK(configured_binding(input_action::right, controls).virtual_key == 'D');
    WAYNE_CHECK(configured_binding(input_action::jump, controls).virtual_key == VK_SPACE);
    const int activation = 'C';
    const auto physical = [](std::uint16_t key) { return key == 'C'; };
    WAYNE_CHECK(features::misc::input_lifecycle::activation_held(activation, physical));
    WAYNE_CHECK(configured_binding(input_action::jump, controls).virtual_key != activation);
    WAYNE_CHECK(configured_binding(input_action::attack, controls).device
        == input_device::mouse_primary);
    WAYNE_CHECK(configured_binding(input_action::attack2, controls).device
        == input_device::mouse_secondary);
    controls.jump = 'J';
    controls.attack = 'Q';
    WAYNE_CHECK(configured_binding(input_action::jump, controls).virtual_key == 'J');
    WAYNE_CHECK(configured_binding(input_action::attack, controls).virtual_key == 'Q');
    controls.jump = VK_XBUTTON1;
    WAYNE_CHECK(!configured_binding(input_action::jump, controls));
    controls.jump = 0;
    WAYNE_CHECK(!configured_binding(input_action::jump, controls));
    controls.jump = 300;
    WAYNE_CHECK(!configured_binding(input_action::jump, controls));
    WAYNE_CHECK(!configured_binding(input_action::count, controls));
}
