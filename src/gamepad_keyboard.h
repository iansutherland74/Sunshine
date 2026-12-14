/**
 * @file src/gamepad_keyboard.h
 * @brief Translate Moonlight gamepad state into keyboard, mouse, and scroll actions.
 */
#pragma once

// standard includes
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// local includes
#include "src/platform/common.h"

namespace gamepad_keyboard {
  /**
   * @brief Keyboard key or mouse button a control can drive.
   */
  enum class binding_e : std::uint8_t {
    none,  ///< Control produces no key or button.
    key_a,  ///< A key.
    key_b,  ///< B key.
    key_c,  ///< C key.
    key_d,  ///< D key.
    key_e,  ///< E key.
    key_f,  ///< F key.
    key_q,  ///< Q key.
    key_r,  ///< R key.
    key_s,  ///< S key.
    key_v,  ///< V key.
    key_w,  ///< W key.
    key_space,  ///< Space key.
    key_lctrl,  ///< Left Control key.
    key_lshift,  ///< Left Shift key.
    key_esc,  ///< Escape key.
    key_tab,  ///< Tab key.
    key_up,  ///< Up arrow key.
    key_down,  ///< Down arrow key.
    key_left,  ///< Left arrow key.
    key_right,  ///< Right arrow key.
    mouse_left,  ///< Primary mouse button.
    mouse_right,  ///< Secondary mouse button.
    mouse_middle,  ///< Middle mouse button.
    count  ///< Number of bindings, not a selectable binding.
  };

  /**
   * @brief Gamepad control that can be assigned a binding.
   */
  enum class control_e : std::uint8_t {
    a,  ///< A / Cross button.
    b,  ///< B / Circle button.
    x,  ///< X / Square button.
    y,  ///< Y / Triangle button.
    lb,  ///< Left bumper.
    rb,  ///< Right bumper.
    start,  ///< Start / menu button.
    back,  ///< Back / select / view button.
    ls_click,  ///< Left stick click.
    rs_click,  ///< Right stick click.
    dpad_up,  ///< D-pad up.
    dpad_down,  ///< D-pad down.
    dpad_left,  ///< D-pad left.
    dpad_right,  ///< D-pad right.
    ls_left,  ///< Left stick pushed left.
    ls_right,  ///< Left stick pushed right.
    ls_up,  ///< Left stick pushed up.
    ls_down,  ///< Left stick pushed down.
    lt,  ///< Left trigger.
    rt,  ///< Right trigger.
    count  ///< Number of controls.
  };

  /**
   * @brief How a trigger turns pressure into host input.
   */
  enum class trigger_mode_e : std::uint8_t {
    digital,  ///< Hold the mapped button while the trigger is at or above the threshold.
    pulse,  ///< Press and release the mapped button with a duty cycle that follows pressure.
    scroll,  ///< Drive continuous scroll speed from pressure.
    mouse_axis  ///< Add pointer movement on one axis in proportion to pressure.
  };

  /**
   * @brief How far the left stick must move before WASD responds.
   */
  enum class stick_mode_e : std::uint8_t {
    digital,  ///< Hold the mapped key while the axis is outside the deadzone.
    pulse  ///< Pulse the mapped key with a duty cycle that follows deflection.
  };

  /**
   * @brief Pointer axis used by a trigger in mouse-axis mode.
   */
  enum class pointer_axis_e : std::uint8_t {
    x,  ///< Move the pointer right as pressure increases.
    negative_x,  ///< Move the pointer left as pressure increases.
    y,  ///< Move the pointer up as pressure increases.
    negative_y  ///< Move the pointer down as pressure increases.
  };

  /**
   * @brief Scroll direction used by a trigger in scroll mode.
   */
  enum class scroll_dir_e : std::uint8_t {
    up,  ///< Scroll upward.
    down,  ///< Scroll downward.
    left,  ///< Scroll left.
    right  ///< Scroll right.
  };

  /**
   * @brief One host action produced by a gamepad sample.
   */
  struct output_t {
    /**
     * @brief Kind of host action.
     */
    enum class kind_e : std::uint8_t {
      key,  ///< Keyboard key edge.
      mouse_button,  ///< Mouse button edge.
      mouse_move,  ///< Pointer movement. Positive x is right and positive y is down.
      scroll  ///< Scroll ticks. Positive y is up and positive x is right.
    };

    kind_e kind = kind_e::key;  ///< Action kind.
    binding_e binding = binding_e::none;  ///< Key or mouse button for an edge action.
    bool pressed = false;  ///< True when an edge action is a press.
    int dx = 0;  ///< Horizontal mouse or scroll component.
    int dy = 0;  ///< Vertical mouse or scroll component.
  };

  /**
   * @brief Tunables and control bindings for the translator.
   */
  struct settings_t {
    int deadzone = 6553;  ///< Stick counts ignored around center, from 0 through 32767.
    int sensitivity = 16;  ///< Pointer pixels per packet at full deflection or full trigger pressure.
    int pulse_hz = 25;  ///< Pulse rate in hertz.
    int scroll_speed = 480;  ///< Scroll pixels per second at full trigger pressure.
    int trigger_threshold = 30;  ///< Trigger counts ignored below this value, from 0 through 255.
    stick_mode_e stick_mode = stick_mode_e::digital;  ///< Left-stick WASD response.
    trigger_mode_e lt_mode = trigger_mode_e::digital;  ///< Left-trigger response.
    trigger_mode_e rt_mode = trigger_mode_e::digital;  ///< Right-trigger response.
    pointer_axis_e lt_axis = pointer_axis_e::negative_x;  ///< Left-trigger pointer axis in mouse-axis mode.
    pointer_axis_e rt_axis = pointer_axis_e::x;  ///< Right-trigger pointer axis in mouse-axis mode.
    scroll_dir_e lt_scroll = scroll_dir_e::down;  ///< Left-trigger scroll direction.
    scroll_dir_e rt_scroll = scroll_dir_e::up;  ///< Right-trigger scroll direction.
    std::array<binding_e, static_cast<std::size_t>(control_e::count)> bindings {};  ///< Binding for each control.
  };

  /**
   * @brief Built-in Stadia-style keyboard and mouse mapping.
   *
   * @return Settings with the default bindings and analogue modes.
   */
  settings_t default_settings();

  /**
   * @brief Build settings from the current Sunshine configuration.
   *
   * @return Defaults overridden by `gamepad_keyboard_*` configuration.
   */
  settings_t settings_from_config();

  /**
   * @brief Apply `key=value` overrides to a settings object.
   *
   * @param text Comma-separated assignments such as `lt_mode=pulse,lt=space`.
   * @param settings Settings updated with every recognized assignment.
   * @return True when every non-empty assignment was recognized.
   */
  bool parse_map(std::string_view text, settings_t &settings);

  /**
   * @brief Scale a stick axis to the unit interval after its deadzone.
   *
   * @param axis Signed stick value.
   * @param deadzone Absolute counts ignored around zero.
   * @return Magnitude from 0 at the deadzone to 1 at full deflection.
   */
  double normalize_stick(int axis, int deadzone);

  /**
   * @brief Scale a trigger to the unit interval after its threshold.
   *
   * @param value Trigger value from 0 through 255.
   * @param threshold Counts below this value produce no pressure.
   * @return 0 below the threshold and 1 at full pull.
   */
  double normalize_trigger(int value, int threshold);

  /**
   * @brief Report whether a proportional pulse is in its on phase.
   *
   * Full pressure stays on. Zero pressure stays off. Partial pressure is on for
   * that fraction of each `1 / hz` period. The on phase starts at each period boundary.
   *
   * @param pressure Unit pressure from 0 through 1.
   * @param hz Pulse rate in hertz.
   * @param time_seconds Sample time in seconds.
   * @return True when the mapped control should be held at this time.
   */
  bool pulse_is_down(double pressure, double hz, double time_seconds);

  /**
   * @brief Move a fractional pixel accumulator by one sample.
   *
   * @param remainder Fractional pixels retained from earlier samples.
   * @param sample Pixels to add. May be negative.
   * @return Whole pixels to emit, toward zero.
   */
  int accumulate_pixels(double &remainder, double sample);

  /**
   * @brief True when this host should translate gamepads instead of creating a virtual pad.
   *
 * On macOS, explicit `keyboard_mouse` translates, and so does any other driver except `none`
 * when a virtual gamepad cannot be created. Other platforms keep their virtual gamepad path.
 * This does not change the broker licence check.
   *
   * @param virtual_gamepad_ready True when the virtual gamepad backend can create a pad.
   * @return True when gamepad packets should become keyboard and mouse actions.
   */
  bool uses_keyboard_mouse(bool virtual_gamepad_ready);

  /**
   * @brief Per-controller press state and fractional pointer motion.
   */
  class session_t {
  public:
    /**
     * @brief Start from the supplied mapping.
     *
     * @param settings Mapping and analogue tunables.
     */
    explicit session_t(settings_t settings);

    /**
     * @brief Replace the mapping without releasing controls that are already held.
     *
     * @param settings Mapping and analogue tunables.
     */
    void set_settings(settings_t settings);

    /**
     * @brief Remember a controller slot.
     *
     * @param index Global controller index.
     */
    void alloc(int index);

    /**
     * @brief True when the slot was allocated and has not been released.
     *
     * @param index Global controller index.
     * @return True when the slot is live.
     */
    bool allocated(int index) const;

    /**
     * @brief Translate one controller sample.
     *
     * @param index Global controller index.
     * @param state Moonlight button and axis state.
     * @param time_seconds Sample time in seconds, used by pulse and scroll.
     * @return Edges and movement since the previous sample.
     */
    std::vector<output_t> update(int index, const platf::gamepad_state_t &state, double time_seconds);

    /**
     * @brief Release every control held by one controller.
     *
     * @param index Global controller index.
     * @return Release edges for controls no other controller is holding.
     */
    std::vector<output_t> release(int index);

    /**
     * @brief Release every controller.
     *
     * @return Release edges for controls that were held.
     */
    std::vector<output_t> release_all();

  private:
    /**
     * @brief State retained for one controller slot.
     */
    struct pad_t {
      bool active = false;  ///< True after alloc until release.
      std::array<bool, static_cast<std::size_t>(binding_e::count)> down {};  ///< Binding held by this pad.
      double mouse_remainder_x = 0;  ///< Fractional horizontal pointer pixels.
      double mouse_remainder_y = 0;  ///< Fractional vertical pointer pixels.
      double scroll_remainder_x = 0;  ///< Fractional horizontal scroll pixels.
      double scroll_remainder_y = 0;  ///< Fractional vertical scroll pixels.
      double last_time = -1;  ///< Previous sample time, or -1 before the first sample.
    };

    /**
     * @brief Apply a desired binding mask to one pad and record edges.
     *
     * @param pad Controller slot being updated.
     * @param desired Bindings that should be down after this sample.
     * @param out Edges appended for bindings whose shared hold count crosses zero.
     */
    void apply_bindings(pad_t &pad, const std::array<bool, static_cast<std::size_t>(binding_e::count)> &desired, std::vector<output_t> &out);

    settings_t settings_;  ///< Mapping used for the next sample.
    std::array<pad_t, platf::MAX_GAMEPADS> pads_ {};  ///< Per-controller memory.
    std::array<int, static_cast<std::size_t>(binding_e::count)> held_ {};  ///< Controllers currently holding each binding.
  };

  /**
   * @brief Process-wide translator used by the platform input backend.
   *
   * @return Session that survives across controller packets.
   */
  session_t &shared_session();

  /**
   * @brief Deliver translated actions to the host.
   *
   * On macOS this posts CGEvent keyboard, mouse, and scroll events. Other platforms ignore them.
   *
   * @param outputs Actions from one sample or release.
   */
  void post_events(const std::vector<output_t> &outputs);
}  // namespace gamepad_keyboard
