/**
 * @file tests/unit/test_gamepad_keyboard.cpp
 * @brief Tests for gamepad keyboard and mouse translation.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <vector>

// local includes
#include <src/config.h>
#include <src/gamepad_keyboard.h>

namespace {
  using gamepad_keyboard::binding_e;
  using gamepad_keyboard::output_t;
  using gamepad_keyboard::session_t;
  using gamepad_keyboard::settings_t;
  using gamepad_keyboard::stick_mode_e;
  using gamepad_keyboard::trigger_mode_e;

  /**
   * @brief Find the first output of one kind.
   *
   * @param outputs Actions from a sample.
   * @param kind Kind to find.
   * @return Pointer to the action, or null when it is absent.
   */
  const output_t *find_kind(const std::vector<output_t> &outputs, output_t::kind_e kind) {
    for (const auto &output : outputs) {
      if (output.kind == kind) {
        return &output;
      }
    }
    return nullptr;
  }

  /**
   * @brief True when the sample presses or releases a binding.
   *
   * @param outputs Actions from a sample.
   * @param binding Binding to find.
   * @param pressed Expected edge direction.
   * @return True when a matching edge is present.
   */
  bool has_edge(const std::vector<output_t> &outputs, binding_e binding, bool pressed) {
    for (const auto &output : outputs) {
      if (output.binding == binding && output.pressed == pressed && (output.kind == output_t::kind_e::key || output.kind == output_t::kind_e::mouse_button)) {
        return true;
      }
    }
    return false;
  }

  /**
   * @brief Empty controller state.
   *
   * @return Zeroed gamepad state.
   */
  platf::gamepad_state_t state_at_rest() {
    return {};
  }
}  // namespace

TEST(GamepadKeyboardMathTest, PulseDutyCycleFollowsPressureAtTheConfiguredRate) {
  EXPECT_FALSE(gamepad_keyboard::pulse_is_down(0.0, 25.0, 0.0));
  EXPECT_FALSE(gamepad_keyboard::pulse_is_down(0.5, 0.0, 0.0));
  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(1.0, 25.0, 0.03));

  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(0.5, 25.0, 0.0));
  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(0.5, 25.0, 0.019));
  EXPECT_FALSE(gamepad_keyboard::pulse_is_down(0.5, 25.0, 0.02));
  EXPECT_FALSE(gamepad_keyboard::pulse_is_down(0.5, 25.0, 0.039));
  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(0.5, 25.0, 0.04));

  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(0.25, 20.0, 0.0));
  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(0.25, 20.0, 0.0124));
  EXPECT_FALSE(gamepad_keyboard::pulse_is_down(0.25, 20.0, 0.0125));
  EXPECT_FALSE(gamepad_keyboard::pulse_is_down(0.25, 20.0, -0.001));
  EXPECT_TRUE(gamepad_keyboard::pulse_is_down(0.25, 20.0, -0.05));
}

TEST(GamepadKeyboardMathTest, TriggerThresholdAndFullScale) {
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_trigger(29, 30), 0.0);
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_trigger(30, 30), 0.0);
  EXPECT_NEAR(gamepad_keyboard::normalize_trigger(30 + 112, 30), 112.0 / 225.0, 1e-12);
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_trigger(255, 30), 1.0);
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_trigger(0, 0), 0.0);
  EXPECT_NEAR(gamepad_keyboard::normalize_trigger(1, 0), 1.0 / 255.0, 1e-12);
}

TEST(GamepadKeyboardMathTest, StickDeadzoneReachesFullScaleAtTheEndOfTravel) {
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_stick(6553, 6553), 0.0);
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_stick(-6553, 6553), 0.0);
  EXPECT_GT(gamepad_keyboard::normalize_stick(6554, 6553), 0.0);
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_stick(32767, 6553), 1.0);
  EXPECT_DOUBLE_EQ(gamepad_keyboard::normalize_stick(-32768, 6553), 1.0);
}

TEST(GamepadKeyboardMathTest, PixelAccumulatorKeepsTheFractionalRemainder) {
  double remainder = 0;
  EXPECT_EQ(gamepad_keyboard::accumulate_pixels(remainder, 0.6), 0);
  EXPECT_NEAR(remainder, 0.6, 1e-12);
  EXPECT_EQ(gamepad_keyboard::accumulate_pixels(remainder, 0.6), 1);
  EXPECT_NEAR(remainder, 0.2, 1e-12);
  EXPECT_EQ(gamepad_keyboard::accumulate_pixels(remainder, -0.7), -0);
  EXPECT_NEAR(remainder, -0.5, 1e-12);
}

TEST(GamepadKeyboardMapTest, DefaultMappingMatchesTheStadiaLayout) {
  const auto settings = gamepad_keyboard::default_settings();
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::ls_up)], binding_e::key_w);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::ls_left)], binding_e::key_a);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::ls_down)], binding_e::key_s);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::ls_right)], binding_e::key_d);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::a)], binding_e::key_space);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::b)], binding_e::key_lctrl);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::x)], binding_e::key_r);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::y)], binding_e::key_e);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::lb)], binding_e::key_q);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::rb)], binding_e::key_f);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::start)], binding_e::key_esc);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::back)], binding_e::key_tab);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::ls_click)], binding_e::key_lshift);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::rs_click)], binding_e::key_v);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::rt)], binding_e::mouse_left);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::lt)], binding_e::mouse_right);
  EXPECT_EQ(settings.lt_mode, trigger_mode_e::digital);
  EXPECT_EQ(settings.rt_mode, trigger_mode_e::digital);
  EXPECT_EQ(settings.stick_mode, stick_mode_e::digital);
}

TEST(GamepadKeyboardMapTest, ParsesTriggerModesAndRejectsUnknownTokens) {
  auto settings = gamepad_keyboard::default_settings();
  EXPECT_TRUE(gamepad_keyboard::parse_map("lt_mode=pulse, lt=w, rt_mode=scroll, rt_scroll=left, ls_mode=pulse", settings));
  EXPECT_EQ(settings.lt_mode, trigger_mode_e::pulse);
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::lt)], binding_e::key_w);
  EXPECT_EQ(settings.rt_mode, trigger_mode_e::scroll);
  EXPECT_EQ(settings.rt_scroll, gamepad_keyboard::scroll_dir_e::left);
  EXPECT_EQ(settings.stick_mode, stick_mode_e::pulse);

  settings = gamepad_keyboard::default_settings();
  EXPECT_TRUE(gamepad_keyboard::parse_map("lt_mode=mouse, lt_axis=-y", settings));
  EXPECT_EQ(settings.lt_mode, trigger_mode_e::mouse_axis);
  EXPECT_EQ(settings.lt_axis, gamepad_keyboard::pointer_axis_e::negative_y);
  EXPECT_FALSE(gamepad_keyboard::parse_map("not_a_control=space", settings));
  EXPECT_EQ(settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::a)], binding_e::key_space);
}

TEST(GamepadKeyboardSessionTest, DigitalButtonsPressAndRelease) {
  session_t session {gamepad_keyboard::default_settings()};
  auto state = state_at_rest();
  state.buttonFlags = platf::A | platf::START;
  state.lsY = 32767;
  const auto pressed = session.update(0, state, 0);
  EXPECT_TRUE(has_edge(pressed, binding_e::key_space, true));
  EXPECT_TRUE(has_edge(pressed, binding_e::key_esc, true));
  EXPECT_TRUE(has_edge(pressed, binding_e::key_w, true));

  state.buttonFlags = platf::START;
  state.lsY = 0;
  const auto released = session.update(0, state, 0.01);
  EXPECT_TRUE(has_edge(released, binding_e::key_space, false));
  EXPECT_TRUE(has_edge(released, binding_e::key_w, false));
  EXPECT_FALSE(has_edge(released, binding_e::key_esc, false));
}

TEST(GamepadKeyboardSessionTest, RightStickLooksAndRespectsTheDeadzone) {
  auto settings = gamepad_keyboard::default_settings();
  settings.deadzone = 0;
  settings.sensitivity = 16;
  session_t session {settings};

  auto state = state_at_rest();
  state.rsX = 32767;
  state.rsY = 32767;
  const auto moved = session.update(0, state, 0);
  const auto *motion = find_kind(moved, output_t::kind_e::mouse_move);
  ASSERT_NE(motion, nullptr);
  EXPECT_EQ(motion->dx, 16);
  EXPECT_EQ(motion->dy, -16);

  state.rsX = 0;
  state.rsY = 0;
  EXPECT_EQ(find_kind(session.update(0, state, 0.01), output_t::kind_e::mouse_move), nullptr);
}

TEST(GamepadKeyboardSessionTest, DigitalTriggerClicksAtTheThreshold) {
  auto settings = gamepad_keyboard::default_settings();
  settings.trigger_threshold = 30;
  session_t session {settings};
  auto state = state_at_rest();
  state.rt = 29;
  EXPECT_FALSE(has_edge(session.update(0, state, 0), binding_e::mouse_left, true));
  state.rt = 30;
  EXPECT_TRUE(has_edge(session.update(0, state, 0.01), binding_e::mouse_left, true));
  state.rt = 0;
  EXPECT_TRUE(has_edge(session.update(0, state, 0.02), binding_e::mouse_left, false));
}

TEST(GamepadKeyboardSessionTest, TriggerPulseHoldsOnlyDuringItsDutyCycle) {
  auto settings = gamepad_keyboard::default_settings();
  settings.trigger_threshold = 0;
  settings.pulse_hz = 25;
  settings.lt_mode = trigger_mode_e::pulse;
  settings.bindings[static_cast<std::size_t>(gamepad_keyboard::control_e::lt)] = binding_e::key_w;
  session_t session {settings};

  auto state = state_at_rest();
  state.lt = 255;
  EXPECT_TRUE(has_edge(session.update(0, state, 0.03), binding_e::key_w, true));
  EXPECT_FALSE(has_edge(session.update(0, state, 0.05), binding_e::key_w, false));

  state.lt = 127;
  session_t second {settings};
  EXPECT_TRUE(has_edge(second.update(0, state, 0.0), binding_e::key_w, true));
  EXPECT_TRUE(has_edge(second.update(0, state, 0.02), binding_e::key_w, false));
  EXPECT_TRUE(has_edge(second.update(0, state, 0.04), binding_e::key_w, true));
}

TEST(GamepadKeyboardSessionTest, TriggerScrollSpeedFollowsPressureAndClampsLongGaps) {
  auto settings = gamepad_keyboard::default_settings();
  settings.trigger_threshold = 0;
  settings.scroll_speed = 480;
  settings.rt_mode = trigger_mode_e::scroll;
  settings.rt_scroll = gamepad_keyboard::scroll_dir_e::up;
  session_t session {settings};
  auto state = state_at_rest();
  state.rt = 255;
  EXPECT_EQ(find_kind(session.update(0, state, 0.0), output_t::kind_e::scroll), nullptr);
  const auto scrolled = session.update(0, state, 0.5);
  const auto *wheel = find_kind(scrolled, output_t::kind_e::scroll);
  ASSERT_NE(wheel, nullptr);
  EXPECT_EQ(wheel->dy, 48);
  EXPECT_EQ(wheel->dx, 0);
}

TEST(GamepadKeyboardSessionTest, TriggerMouseAxisAddsToThePointer) {
  auto settings = gamepad_keyboard::default_settings();
  settings.trigger_threshold = 0;
  settings.sensitivity = 10;
  settings.lt_mode = trigger_mode_e::mouse_axis;
  settings.lt_axis = gamepad_keyboard::pointer_axis_e::negative_y;
  session_t session {settings};
  auto state = state_at_rest();
  state.lt = 255;
  const auto moved = session.update(0, state, 0);
  const auto *motion = find_kind(moved, output_t::kind_e::mouse_move);
  ASSERT_NE(motion, nullptr);
  EXPECT_EQ(motion->dx, 0);
  EXPECT_EQ(motion->dy, 10);
}

TEST(GamepadKeyboardSessionTest, StickPulseUsesTheSameDutyCycleAsATrigger) {
  auto settings = gamepad_keyboard::default_settings();
  settings.deadzone = 0;
  settings.pulse_hz = 10;
  settings.stick_mode = stick_mode_e::pulse;
  session_t session {settings};
  auto state = state_at_rest();
  state.lsX = 32767;
  EXPECT_TRUE(has_edge(session.update(0, state, 0.06), binding_e::key_d, true));
  EXPECT_FALSE(has_edge(session.update(0, state, 0.07), binding_e::key_d, false));

  state.lsX = 16383;
  session_t partial {settings};
  EXPECT_TRUE(has_edge(partial.update(0, state, 0.0), binding_e::key_d, true));
  EXPECT_TRUE(has_edge(partial.update(0, state, 0.05), binding_e::key_d, false));
}

TEST(GamepadKeyboardSessionTest, ControllersShareAKeyUntilTheLastOneReleasesIt) {
  session_t session {gamepad_keyboard::default_settings()};
  auto state = state_at_rest();
  state.buttonFlags = platf::A;
  EXPECT_TRUE(has_edge(session.update(0, state, 0), binding_e::key_space, true));
  EXPECT_FALSE(has_edge(session.update(1, state, 0.01), binding_e::key_space, true));
  state.buttonFlags = 0;
  EXPECT_FALSE(has_edge(session.update(0, state, 0.02), binding_e::key_space, false));
  EXPECT_TRUE(has_edge(session.update(1, state, 0.03), binding_e::key_space, false));
}

TEST(GamepadKeyboardSessionTest, ReleasingAControllerClearsItsKeys) {
  session_t session {gamepad_keyboard::default_settings()};
  auto state = state_at_rest();
  state.buttonFlags = platf::B;
  EXPECT_TRUE(has_edge(session.update(0, state, 0), binding_e::key_lctrl, true));
  EXPECT_TRUE(has_edge(session.release(0), binding_e::key_lctrl, false));
  EXPECT_TRUE(session.release(0).empty());
}

TEST(GamepadKeyboardConfigTest, ExplicitDriverIsMacOnlyAndNoneNeverTranslates) {
  const auto original_controller = config::input.controller;
  const auto original_driver = config::input.gamepad_driver;
  config::input.controller = true;
  config::input.gamepad_driver = config::GAMEPAD_DRIVER_NONE;
  EXPECT_FALSE(gamepad_keyboard::uses_keyboard_mouse(false));

  config::input.gamepad_driver = config::GAMEPAD_DRIVER_KEYBOARD_MOUSE;
#ifdef __APPLE__
  EXPECT_TRUE(gamepad_keyboard::uses_keyboard_mouse(true));
  EXPECT_TRUE(gamepad_keyboard::uses_keyboard_mouse(false));
  config::input.gamepad_driver = config::GAMEPAD_DRIVER_VIRTUALHID;
  EXPECT_TRUE(gamepad_keyboard::uses_keyboard_mouse(false));
  EXPECT_FALSE(gamepad_keyboard::uses_keyboard_mouse(true));
#else
  EXPECT_FALSE(gamepad_keyboard::uses_keyboard_mouse(false));
  EXPECT_FALSE(gamepad_keyboard::uses_keyboard_mouse(true));
#endif
  config::input.controller = original_controller;
  config::input.gamepad_driver = original_driver;
}
