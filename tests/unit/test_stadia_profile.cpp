/**
 * @file tests/unit/test_stadia_profile.cpp
 * @brief Tests for the opt-in Stadia controller report layout.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <algorithm>
#include <cstdint>
#include <vector>

// lib includes
#include <libvirtualhid/profiles.hpp>
#include <libvirtualhid/report.hpp>

namespace {
  /**
   * @brief Press one logical button on an otherwise idle pad.
   *
   * @param button Button to press.
   * @return State with that button down.
   */
  lvh::GamepadState press(lvh::GamepadButton button) {
    lvh::GamepadState state;
    state.buttons.set(button);
    return state;
  }
}  // namespace

TEST(StadiaProfileTest, AdvertisesStadiaIdentityWithAGenericBrokerKind) {
  const auto profile = lvh::profiles::stadia_gamepad();
  EXPECT_EQ(profile.gamepad_kind, lvh::GamepadProfileKind::generic);
  EXPECT_TRUE(profile.stadia_report_layout);
  EXPECT_EQ(profile.vendor_id, 0x18D1);
  EXPECT_EQ(profile.product_id, 0x9400);
  EXPECT_EQ(profile.name, "Stadia Controller");
  EXPECT_EQ(profile.manufacturer, "Google Inc.");
  EXPECT_EQ(profile.report_id, 0x03);
  EXPECT_EQ(profile.input_report_size, 11U);
  EXPECT_EQ(profile.output_report_size, 5U);
  EXPECT_TRUE(profile.capabilities.supports_rumble);
  EXPECT_FALSE(profile.report_descriptor.empty());
  EXPECT_NE(std::ranges::search(profile.report_descriptor, std::vector<std::uint8_t> {0x85, 0x03}).begin(), profile.report_descriptor.end());
  EXPECT_NE(std::ranges::search(profile.report_descriptor, std::vector<std::uint8_t> {0x85, 0x05}).begin(), profile.report_descriptor.end());
}

TEST(StadiaProfileTest, PacksTheSdlButtonAndStickLayout) {
  const auto profile = lvh::profiles::stadia_gamepad();
  const auto idle = lvh::reports::pack_input_report(profile, {});
  ASSERT_EQ(idle.size(), 11U);
  EXPECT_EQ(idle[0], 0x03);
  EXPECT_EQ(idle[1], 8);
  EXPECT_EQ(idle[2], 0);
  EXPECT_EQ(idle[3], 0);
  EXPECT_EQ(idle[4], 128);
  EXPECT_EQ(idle[8], 0);
  EXPECT_EQ(idle[9], 0);

  const auto guide = lvh::reports::pack_input_report(profile, press(lvh::GamepadButton::guide));
  EXPECT_EQ(guide[2] & 0x10, 0x10);
  const auto capture = lvh::reports::pack_input_report(profile, press(lvh::GamepadButton::misc1));
  EXPECT_EQ(capture[2] & 0x01, 0x01);
  const auto face = lvh::reports::pack_input_report(profile, press(lvh::GamepadButton::a));
  EXPECT_EQ(face[3] & 0x40, 0x40);

  lvh::GamepadState assistant;
  assistant.stadia_assistant = true;
  const auto assistant_report = lvh::reports::pack_input_report(profile, assistant);
  EXPECT_EQ(assistant_report[2] & 0x02, 0x02);

  lvh::GamepadState look;
  look.left_stick.x = 1.0F;
  look.left_stick.y = 1.0F;
  look.left_trigger = 1.0F;
  look.right_trigger = 1.0F;
  const auto axes = lvh::reports::pack_input_report(profile, look);
  EXPECT_EQ(axes[4], 255);
  EXPECT_EQ(axes[5], 1);
  EXPECT_EQ(axes[8], 255);
  EXPECT_EQ(axes[9], 255);

  lvh::GamepadState hat;
  hat.buttons.set(lvh::GamepadButton::dpad_up);
  EXPECT_EQ(lvh::reports::pack_input_report(profile, hat)[1], 0);
}

TEST(StadiaProfileTest, DecodesRumbleReportFiveIntoMoonlightMotors) {
  const auto profile = lvh::profiles::stadia_gamepad();
  const std::vector<std::uint8_t> report {0x05, 0x34, 0x12, 0x78, 0x56};
  const auto output = lvh::reports::parse_output_report(profile, report);
  EXPECT_EQ(output.kind, lvh::GamepadOutputKind::rumble);
  EXPECT_EQ(output.low_frequency_rumble, 0x1234);
  EXPECT_EQ(output.high_frequency_rumble, 0x5678);
}

TEST(StadiaProfileTest, GenericProfilesDoNotUseTheStadiaPacker) {
  const auto generic = lvh::profiles::generic_gamepad();
  EXPECT_FALSE(generic.stadia_report_layout);
  EXPECT_EQ(generic.gamepad_kind, lvh::GamepadProfileKind::generic);
  const auto report = lvh::reports::pack_input_report(generic, {});
  EXPECT_EQ(report[0], generic.report_id);
  EXPECT_NE(report[0], 0x03);
}
