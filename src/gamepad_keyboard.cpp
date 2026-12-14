/**
 * @file src/gamepad_keyboard.cpp
 * @brief Gamepad to keyboard and mouse translation.
 */

// standard includes
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <utility>

// local includes
#include "src/config.h"
#include "src/gamepad_keyboard.h"

namespace {
  /**
   * @brief Index of a binding in a fixed table.
   *
   * @param binding Binding to index.
   * @return Table index.
   */
  constexpr std::size_t binding_index(gamepad_keyboard::binding_e binding) {
    return static_cast<std::size_t>(binding);
  }

  /**
   * @brief Index of a control in a fixed table.
   *
   * @param control Control to index.
   * @return Table index.
   */
  constexpr std::size_t control_index(gamepad_keyboard::control_e control) {
    return static_cast<std::size_t>(control);
  }

  /**
   * @brief True when the binding is a mouse button.
   *
   * @param binding Binding to classify.
   * @return True for mouse buttons.
   */
  constexpr bool is_mouse_button(gamepad_keyboard::binding_e binding) {
    using enum gamepad_keyboard::binding_e;
    return binding == mouse_left || binding == mouse_right || binding == mouse_middle;
  }

  /**
   * @brief Trim ASCII spaces and tabs from both ends of a token.
   *
   * @param text Token that may include surrounding whitespace.
   * @return Trimmed view, or empty when the token is blank.
   */
  std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
      text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
      text.remove_suffix(1);
    }
    return text;
  }

  /**
   * @brief Compare an assignment token without regard to case.
   *
   * @param text Token from the map.
   * @param expected Lowercase name to match.
   * @return True when the token matches.
   */
  bool equals_ignore_case(std::string_view text, std::string_view expected) {
    if (text.size() != expected.size()) {
      return false;
    }
    for (std::size_t index = 0; index < text.size(); ++index) {
      const auto left = static_cast<unsigned char>(text[index]);
      const auto right = static_cast<unsigned char>(expected[index]);
      if (std::tolower(left) != std::tolower(right)) {
        return false;
      }
    }
    return true;
  }

  /**
   * @brief Resolve a binding name.
   *
   * @param name Binding token such as `space` or `mouse_left`.
   * @param binding Receives the binding when the name is known.
   * @return True when the name was recognized.
   */
  bool parse_binding(std::string_view name, gamepad_keyboard::binding_e &binding) {
    using enum gamepad_keyboard::binding_e;
    const std::pair<std::string_view, gamepad_keyboard::binding_e> names[] {
      {"a", key_a},
      {"b", key_b},
      {"c", key_c},
      {"d", key_d},
      {"e", key_e},
      {"f", key_f},
      {"q", key_q},
      {"r", key_r},
      {"s", key_s},
      {"v", key_v},
      {"w", key_w},
      {"space", key_space},
      {"lctrl", key_lctrl},
      {"ctrl", key_lctrl},
      {"lshift", key_lshift},
      {"shift", key_lshift},
      {"esc", key_esc},
      {"escape", key_esc},
      {"tab", key_tab},
      {"up", key_up},
      {"down", key_down},
      {"left", key_left},
      {"right", key_right},
      {"mouse_left", mouse_left},
      {"mouse_right", mouse_right},
      {"mouse_middle", mouse_middle},
      {"none", none},
    };
    for (const auto &[token, value] : names) {
      if (equals_ignore_case(name, token)) {
        binding = value;
        return true;
      }
    }
    return false;
  }

  /**
   * @brief Resolve a control name.
   *
   * @param name Control token such as `lt` or `ls_up`.
   * @param control Receives the control when the name is known.
   * @return True when the name was recognized.
   */
  bool parse_control(std::string_view name, gamepad_keyboard::control_e &control) {
    using enum gamepad_keyboard::control_e;
    const std::pair<std::string_view, gamepad_keyboard::control_e> names[] {
      {"a", a},
      {"b", b},
      {"x", x},
      {"y", y},
      {"lb", lb},
      {"rb", rb},
      {"start", start},
      {"back", back},
      {"ls", ls_click},
      {"rs", rs_click},
      {"dpad_up", dpad_up},
      {"dpad_down", dpad_down},
      {"dpad_left", dpad_left},
      {"dpad_right", dpad_right},
      {"ls_left", ls_left},
      {"ls_right", ls_right},
      {"ls_up", ls_up},
      {"ls_down", ls_down},
      {"lt", lt},
      {"rt", rt},
    };
    for (const auto &[token, value] : names) {
      if (equals_ignore_case(name, token)) {
        control = value;
        return true;
      }
    }
    return false;
  }
}  // namespace

namespace gamepad_keyboard {
  settings_t default_settings() {
    settings_t settings;
    const auto bind = [&settings](control_e control, binding_e binding) {
      settings.bindings[control_index(control)] = binding;
    };
    using enum binding_e;
    bind(control_e::ls_left, key_a);
    bind(control_e::ls_right, key_d);
    bind(control_e::ls_up, key_w);
    bind(control_e::ls_down, key_s);
    bind(control_e::a, key_space);
    bind(control_e::b, key_lctrl);
    bind(control_e::x, key_r);
    bind(control_e::y, key_e);
    bind(control_e::lb, key_q);
    bind(control_e::rb, key_f);
    bind(control_e::dpad_up, key_up);
    bind(control_e::dpad_down, key_down);
    bind(control_e::dpad_left, key_left);
    bind(control_e::dpad_right, key_right);
    bind(control_e::start, key_esc);
    bind(control_e::back, key_tab);
    bind(control_e::ls_click, key_lshift);
    bind(control_e::rs_click, key_v);
    bind(control_e::lt, mouse_right);
    bind(control_e::rt, mouse_left);
    return settings;
  }

  bool parse_map(std::string_view text, settings_t &settings) {
    bool valid = true;
    while (!text.empty()) {
      const auto comma = text.find(',');
      auto token = trim(text.substr(0, comma));
      text = comma == std::string_view::npos ? std::string_view {} : text.substr(comma + 1);
      if (token.empty()) {
        continue;
      }

      const auto separator = token.find('=');
      if (separator == std::string_view::npos) {
        valid = false;
        continue;
      }
      const auto key = trim(token.substr(0, separator));
      const auto value = trim(token.substr(separator + 1));

      if (equals_ignore_case(key, "ls_mode")) {
        if (equals_ignore_case(value, "pulse")) {
          settings.stick_mode = stick_mode_e::pulse;
        } else if (equals_ignore_case(value, "digital")) {
          settings.stick_mode = stick_mode_e::digital;
        } else {
          valid = false;
        }
        continue;
      }

      const auto parse_mode = [&](trigger_mode_e &mode) {
        if (equals_ignore_case(value, "digital")) {
          mode = trigger_mode_e::digital;
        } else if (equals_ignore_case(value, "pulse")) {
          mode = trigger_mode_e::pulse;
        } else if (equals_ignore_case(value, "scroll")) {
          mode = trigger_mode_e::scroll;
        } else if (equals_ignore_case(value, "mouse")) {
          mode = trigger_mode_e::mouse_axis;
        } else {
          valid = false;
        }
      };
      if (equals_ignore_case(key, "lt_mode")) {
        parse_mode(settings.lt_mode);
        continue;
      }
      if (equals_ignore_case(key, "rt_mode")) {
        parse_mode(settings.rt_mode);
        continue;
      }

      const auto parse_axis = [&](pointer_axis_e &axis) {
        if (equals_ignore_case(value, "x")) {
          axis = pointer_axis_e::x;
        } else if (equals_ignore_case(value, "-x")) {
          axis = pointer_axis_e::negative_x;
        } else if (equals_ignore_case(value, "y")) {
          axis = pointer_axis_e::y;
        } else if (equals_ignore_case(value, "-y")) {
          axis = pointer_axis_e::negative_y;
        } else {
          valid = false;
        }
      };
      if (equals_ignore_case(key, "lt_axis")) {
        parse_axis(settings.lt_axis);
        continue;
      }
      if (equals_ignore_case(key, "rt_axis")) {
        parse_axis(settings.rt_axis);
        continue;
      }

      const auto parse_scroll = [&](scroll_dir_e &direction) {
        if (equals_ignore_case(value, "up")) {
          direction = scroll_dir_e::up;
        } else if (equals_ignore_case(value, "down")) {
          direction = scroll_dir_e::down;
        } else if (equals_ignore_case(value, "left")) {
          direction = scroll_dir_e::left;
        } else if (equals_ignore_case(value, "right")) {
          direction = scroll_dir_e::right;
        } else {
          valid = false;
        }
      };
      if (equals_ignore_case(key, "lt_scroll")) {
        parse_scroll(settings.lt_scroll);
        continue;
      }
      if (equals_ignore_case(key, "rt_scroll")) {
        parse_scroll(settings.rt_scroll);
        continue;
      }

      control_e control;
      binding_e binding;
      if (!parse_control(key, control) || !parse_binding(value, binding)) {
        valid = false;
        continue;
      }
      settings.bindings[control_index(control)] = binding;
    }
    return valid;
  }

  settings_t settings_from_config() {
    auto settings = default_settings();
    settings.deadzone = config::input.gamepad_keyboard_deadzone;
    settings.sensitivity = config::input.gamepad_keyboard_sensitivity;
    settings.pulse_hz = config::input.gamepad_keyboard_pulse_hz;
    settings.scroll_speed = config::input.gamepad_keyboard_scroll_speed;
    settings.trigger_threshold = config::input.gamepad_keyboard_trigger_threshold;
    settings.stick_mode = config::input.gamepad_keyboard_stick_mode == "pulse" ? stick_mode_e::pulse : stick_mode_e::digital;
    if (!config::input.gamepad_keyboard_map.empty()) {
      parse_map(config::input.gamepad_keyboard_map, settings);
    }
    return settings;
  }

  double normalize_stick(int axis, int deadzone) {
    const int magnitude = std::abs(axis);
    const int clamped_deadzone = std::clamp(deadzone, 0, 32767);
    if (magnitude <= clamped_deadzone) {
      return 0;
    }
    if (magnitude >= 32767) {
      return 1;
    }
    return static_cast<double>(magnitude - clamped_deadzone) / static_cast<double>(32767 - clamped_deadzone);
  }

  double normalize_trigger(int value, int threshold) {
    const int clamped = std::clamp(value, 0, 255);
    const int clamped_threshold = std::clamp(threshold, 0, 255);
    if (clamped < clamped_threshold) {
      return 0;
    }
    if (clamped >= 255) {
      return 1;
    }
    if (clamped_threshold >= 255) {
      return 0;
    }
    return static_cast<double>(clamped - clamped_threshold) / static_cast<double>(255 - clamped_threshold);
  }

  bool pulse_is_down(double pressure, double hz, double time_seconds) {
    if (!(pressure > 0.0) || !(hz > 0.0) || !std::isfinite(time_seconds)) {
      return false;
    }
    if (pressure >= 1.0) {
      return true;
    }
    const double period = 1.0 / hz;
    double phase = std::fmod(time_seconds, period);
    if (phase < 0.0) {
      phase += period;
    }
    return phase < period * pressure;
  }

  int accumulate_pixels(double &remainder, double sample) {
    if (!std::isfinite(sample)) {
      return 0;
    }
    remainder += sample;
    const auto whole = static_cast<int>(std::trunc(remainder));
    remainder -= whole;
    return whole;
  }

  bool uses_keyboard_mouse(bool virtual_gamepad_ready) {
    if (!config::input.controller || config::input.gamepad_driver == config::GAMEPAD_DRIVER_NONE) {
      return false;
    }
    if (config::input.gamepad_driver == config::GAMEPAD_DRIVER_KEYBOARD_MOUSE) {
#ifdef __APPLE__
      return true;
#else
      return false;
#endif
    }
#ifdef __APPLE__
    return !virtual_gamepad_ready;
#else
    return false;
#endif
  }

  session_t::session_t(settings_t settings):
      settings_ {std::move(settings)} {
  }

  void session_t::set_settings(settings_t settings) {
    settings_ = std::move(settings);
  }

  void session_t::alloc(int index) {
    if (index < 0 || index >= static_cast<int>(pads_.size())) {
      return;
    }
    pads_[index].active = true;
  }

  bool session_t::allocated(int index) const {
    return index >= 0 && index < static_cast<int>(pads_.size()) && pads_[index].active;
  }

  void session_t::apply_bindings(pad_t &pad, const std::array<bool, static_cast<std::size_t>(binding_e::count)> &desired, std::vector<output_t> &out) {
    for (std::size_t index = 1; index < desired.size(); ++index) {
      if (desired[index] == pad.down[index]) {
        continue;
      }
      const auto binding = static_cast<binding_e>(index);
      if (desired[index]) {
        if (++held_[index] == 1) {
          output_t edge;
          edge.kind = is_mouse_button(binding) ? output_t::kind_e::mouse_button : output_t::kind_e::key;
          edge.binding = binding;
          edge.pressed = true;
          out.push_back(edge);
        }
      } else if (held_[index] > 0 && --held_[index] == 0) {
        output_t edge;
        edge.kind = is_mouse_button(binding) ? output_t::kind_e::mouse_button : output_t::kind_e::key;
        edge.binding = binding;
        edge.pressed = false;
        out.push_back(edge);
      }
      pad.down[index] = desired[index];
    }
  }

  std::vector<output_t> session_t::update(int index, const platf::gamepad_state_t &state, double time_seconds) {
    std::vector<output_t> out;
    if (index < 0 || index >= static_cast<int>(pads_.size())) {
      return out;
    }
    auto &pad = pads_[index];
    pad.active = true;

    std::array<bool, static_cast<std::size_t>(binding_e::count)> desired {};
    const auto want = [&](control_e control) {
      const auto binding = settings_.bindings[control_index(control)];
      if (binding != binding_e::none) {
        desired[binding_index(binding)] = true;
      }
    };
    const auto button = [&](control_e control, std::uint32_t flag) {
      if ((state.buttonFlags & flag) != 0) {
        want(control);
      }
    };
    button(control_e::a, platf::A);
    button(control_e::b, platf::B);
    button(control_e::x, platf::X);
    button(control_e::y, platf::Y);
    button(control_e::lb, platf::LEFT_BUTTON);
    button(control_e::rb, platf::RIGHT_BUTTON);
    button(control_e::start, platf::START);
    button(control_e::back, platf::BACK);
    button(control_e::ls_click, platf::LEFT_STICK);
    button(control_e::rs_click, platf::RIGHT_STICK);
    button(control_e::dpad_up, platf::DPAD_UP);
    button(control_e::dpad_down, platf::DPAD_DOWN);
    button(control_e::dpad_left, platf::DPAD_LEFT);
    button(control_e::dpad_right, platf::DPAD_RIGHT);

    const auto stick = [&](control_e negative, control_e positive, std::int16_t axis) {
      const double pressure = normalize_stick(axis, settings_.deadzone);
      if (!(pressure > 0.0)) {
        return;
      }
      const bool down = settings_.stick_mode == stick_mode_e::digital || pulse_is_down(pressure, settings_.pulse_hz, time_seconds);
      if (down) {
        want(axis < 0 ? negative : positive);
      }
    };
    stick(control_e::ls_left, control_e::ls_right, state.lsX);
    stick(control_e::ls_down, control_e::ls_up, state.lsY);

    double pointer_x = 0;
    double pointer_y = 0;
    const auto add_pointer = [&](pointer_axis_e axis, double pressure) {
      const double distance = pressure * settings_.sensitivity;
      switch (axis) {
        case pointer_axis_e::x:
          pointer_x += distance;
          break;
        case pointer_axis_e::negative_x:
          pointer_x -= distance;
          break;
        case pointer_axis_e::y:
          pointer_y -= distance;
          break;
        case pointer_axis_e::negative_y:
          pointer_y += distance;
          break;
      }
    };
    const double right_x = state.rsX < 0 ? -normalize_stick(state.rsX, settings_.deadzone) : normalize_stick(state.rsX, settings_.deadzone);
    const double right_y = state.rsY < 0 ? -normalize_stick(state.rsY, settings_.deadzone) : normalize_stick(state.rsY, settings_.deadzone);
    add_pointer(pointer_axis_e::x, right_x);
    add_pointer(pointer_axis_e::y, right_y);

    double scroll_x = 0;
    double scroll_y = 0;
    const double dt = pad.last_time < 0 ? 0 : std::clamp(time_seconds - pad.last_time, 0.0, 0.1);
    pad.last_time = time_seconds;
    const auto trigger = [&](std::uint8_t value, trigger_mode_e mode, control_e control, pointer_axis_e axis, scroll_dir_e direction) {
      const double pressure = normalize_trigger(value, settings_.trigger_threshold);
      const bool digital_down = value > 0 && value >= settings_.trigger_threshold;
      switch (mode) {
        case trigger_mode_e::digital:
          if (digital_down) {
            want(control);
          }
          break;
        case trigger_mode_e::pulse:
          if (pulse_is_down(pressure, settings_.pulse_hz, time_seconds)) {
            want(control);
          }
          break;
        case trigger_mode_e::scroll:
          {
            const double distance = pressure * settings_.scroll_speed * dt;
            switch (direction) {
              case scroll_dir_e::up:
                scroll_y += distance;
                break;
              case scroll_dir_e::down:
                scroll_y -= distance;
                break;
              case scroll_dir_e::left:
                scroll_x -= distance;
                break;
              case scroll_dir_e::right:
                scroll_x += distance;
                break;
            }
            break;
          }
        case trigger_mode_e::mouse_axis:
          add_pointer(axis, pressure);
          break;
      }
    };
    trigger(state.lt, settings_.lt_mode, control_e::lt, settings_.lt_axis, settings_.lt_scroll);
    trigger(state.rt, settings_.rt_mode, control_e::rt, settings_.rt_axis, settings_.rt_scroll);

    apply_bindings(pad, desired, out);

    if (pointer_x == 0) {
      pad.mouse_remainder_x = 0;
    }
    if (pointer_y == 0) {
      pad.mouse_remainder_y = 0;
    }
    const int mouse_dx = accumulate_pixels(pad.mouse_remainder_x, pointer_x);
    const int mouse_dy = accumulate_pixels(pad.mouse_remainder_y, pointer_y);
    if (mouse_dx != 0 || mouse_dy != 0) {
      output_t move;
      move.kind = output_t::kind_e::mouse_move;
      move.dx = mouse_dx;
      move.dy = mouse_dy;
      out.push_back(move);
    }

    if (scroll_x == 0) {
      pad.scroll_remainder_x = 0;
    }
    if (scroll_y == 0) {
      pad.scroll_remainder_y = 0;
    }
    const int wheel_dx = accumulate_pixels(pad.scroll_remainder_x, scroll_x);
    const int wheel_dy = accumulate_pixels(pad.scroll_remainder_y, scroll_y);
    if (wheel_dx != 0 || wheel_dy != 0) {
      output_t wheel;
      wheel.kind = output_t::kind_e::scroll;
      wheel.dx = wheel_dx;
      wheel.dy = wheel_dy;
      out.push_back(wheel);
    }
    return out;
  }

  std::vector<output_t> session_t::release(int index) {
    std::vector<output_t> out;
    if (!allocated(index)) {
      return out;
    }
    auto &pad = pads_[index];
    apply_bindings(pad, {}, out);
    pad = {};
    return out;
  }

  std::vector<output_t> session_t::release_all() {
    std::vector<output_t> out;
    for (int index = 0; index < static_cast<int>(pads_.size()); ++index) {
      auto released = release(index);
      out.insert(out.end(), released.begin(), released.end());
    }
    return out;
  }

  session_t &shared_session() {
    static session_t session {default_settings()};
    return session;
  }

#ifndef __APPLE__
  void post_events(const std::vector<output_t> & /*outputs*/) {
  }
#endif
}  // namespace gamepad_keyboard
