/**
 * @file src/platform/macos/gamepad_keyboard.mm
 * @brief Post gamepad keyboard and mouse actions with CGEvent.
 */

// platform includes
#import <ApplicationServices/ApplicationServices.h>

// local includes
#include "src/gamepad_keyboard.h"

namespace {
  /**
   * @brief macOS virtual key code for a translated binding.
   *
   * @param binding Keyboard binding to post.
   * @return Carbon virtual key code, or -1 when the binding is not a key.
   */
  int key_code(gamepad_keyboard::binding_e binding) {
    switch (binding) {
      case gamepad_keyboard::binding_e::key_a:
        return 0x00;
      case gamepad_keyboard::binding_e::key_s:
        return 0x01;
      case gamepad_keyboard::binding_e::key_d:
        return 0x02;
      case gamepad_keyboard::binding_e::key_f:
        return 0x03;
      case gamepad_keyboard::binding_e::key_c:
        return 0x08;
      case gamepad_keyboard::binding_e::key_v:
        return 0x09;
      case gamepad_keyboard::binding_e::key_b:
        return 0x0B;
      case gamepad_keyboard::binding_e::key_q:
        return 0x0C;
      case gamepad_keyboard::binding_e::key_w:
        return 0x0D;
      case gamepad_keyboard::binding_e::key_e:
        return 0x0E;
      case gamepad_keyboard::binding_e::key_r:
        return 0x0F;
      case gamepad_keyboard::binding_e::key_tab:
        return 0x30;
      case gamepad_keyboard::binding_e::key_space:
        return 0x31;
      case gamepad_keyboard::binding_e::key_esc:
        return 0x35;
      case gamepad_keyboard::binding_e::key_lshift:
        return 0x38;
      case gamepad_keyboard::binding_e::key_lctrl:
        return 0x3B;
      case gamepad_keyboard::binding_e::key_left:
        return 0x7B;
      case gamepad_keyboard::binding_e::key_right:
        return 0x7C;
      case gamepad_keyboard::binding_e::key_down:
        return 0x7D;
      case gamepad_keyboard::binding_e::key_up:
        return 0x7E;
      default:
        return -1;
    }
  }

  /**
   * @brief Post one keyboard edge through the same Post Event path as host keyboard input.
   *
   * @param binding Key binding to press or release.
   * @param pressed True to press the key.
   */
  void post_key(gamepad_keyboard::binding_e binding, bool pressed) {
    const int code = key_code(binding);
    if (code < 0) {
      return;
    }
    CGEventRef event = CGEventCreateKeyboardEvent(nullptr, static_cast<CGKeyCode>(code), pressed);
    if (!event) {
      return;
    }
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
  }

  /**
   * @brief Current pointer location, or the origin when Quartz cannot read it.
   *
   * @return Pointer location in global display coordinates.
   */
  CGPoint pointer_location() {
    CGEventRef event = CGEventCreate(nullptr);
    if (!event) {
      return CGPointMake(0, 0);
    }
    const CGPoint location = CGEventGetLocation(event);
    CFRelease(event);
    return location;
  }

  /**
   * @brief Post a mouse-button edge at the current pointer location.
   *
   * @param binding Mouse button binding.
   * @param pressed True to press the button.
   */
  void post_mouse_button(gamepad_keyboard::binding_e binding, bool pressed) {
    CGMouseButton button = kCGMouseButtonLeft;
    CGEventType type = pressed ? kCGEventLeftMouseDown : kCGEventLeftMouseUp;
    switch (binding) {
      case gamepad_keyboard::binding_e::mouse_right:
        button = kCGMouseButtonRight;
        type = pressed ? kCGEventRightMouseDown : kCGEventRightMouseUp;
        break;
      case gamepad_keyboard::binding_e::mouse_middle:
        button = kCGMouseButtonCenter;
        type = pressed ? kCGEventOtherMouseDown : kCGEventOtherMouseUp;
        break;
      case gamepad_keyboard::binding_e::mouse_left:
        break;
      default:
        return;
    }
    CGEventRef event = CGEventCreateMouseEvent(nullptr, type, pointer_location(), button);
    if (!event) {
      return;
    }
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
  }

  /**
   * @brief Post relative pointer movement.
   *
   * @param dx Pixels to the right.
   * @param dy Pixels downward.
   */
  void post_mouse_move(int dx, int dy) {
    CGPoint location = pointer_location();
    location.x += dx;
    location.y += dy;
    CGEventRef event = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, location, kCGMouseButtonLeft);
    if (!event) {
      return;
    }
    CGEventSetIntegerValueField(event, kCGMouseEventDeltaX, dx);
    CGEventSetIntegerValueField(event, kCGMouseEventDeltaY, dy);
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
  }

  /**
   * @brief Post a pixel scroll.
   *
   * @param dx Pixels to the right.
   * @param dy Pixels upward.
   */
  void post_scroll(int dx, int dy) {
    CGEventRef event = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitPixel, 2, dy, dx);
    if (!event) {
      return;
    }
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
  }
}  // namespace

namespace gamepad_keyboard {
  void post_events(const std::vector<output_t> &outputs) {
    for (const output_t &output : outputs) {
      switch (output.kind) {
        case output_t::kind_e::key:
          post_key(output.binding, output.pressed);
          break;
        case output_t::kind_e::mouse_button:
          post_mouse_button(output.binding, output.pressed);
          break;
        case output_t::kind_e::mouse_move:
          post_mouse_move(output.dx, output.dy);
          break;
        case output_t::kind_e::scroll:
          post_scroll(output.dx, output.dy);
          break;
      }
    }
  }
}  // namespace gamepad_keyboard
