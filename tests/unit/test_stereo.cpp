/**
 * @file tests/unit/test_stereo.cpp
 * @brief Tests for stereoscopic geometry, depth smoothing, and side-by-side composition.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// local includes
#include <src/config.h>
#include <src/process.h>
#include <src/stereo.h>

namespace {
  /**
   * @brief Restore global stereo settings when a test finishes.
   */
  class StereoSettingsGuard {
  public:
    /**
     * @brief Remember stereo settings and point apps.json at a temporary file.
     *
     * `apply_config` copies the packaged apps.json when that path is missing.
     * The packaged assets directory is not present in every test build, so the
     * copy is skipped by creating the destination first.
     */
    StereoSettingsGuard():
        saved_ {config::video.stereo},
        saved_apps_ {config::stream.file_apps},
        apps_file_ {std::filesystem::temp_directory_path() / "sunshine_stereo_test_apps.json"} {
      {
        std::ofstream file {apps_file_};
        file << "{}\n";
      }
      config::stream.file_apps = apps_file_.string();
    }

    /**
     * @brief Put the saved settings and apps path back.
     */
    ~StereoSettingsGuard() {
      config::video.stereo = saved_;
      config::stream.file_apps = saved_apps_;
      std::error_code error;
      std::filesystem::remove(apps_file_, error);
    }

    StereoSettingsGuard(const StereoSettingsGuard &) = delete;
    StereoSettingsGuard &operator=(const StereoSettingsGuard &) = delete;

  private:
    stereo::settings_t saved_;  ///< Settings captured at construction.
    std::string saved_apps_;  ///< Applications path restored after the test.
    std::filesystem::path apps_file_;  ///< Temporary apps.json that already exists.
  };

  /**
   * @brief Fill a BGRX buffer with one color.
   *
   * @param pixels Destination bytes.
   * @param blue Blue channel.
   * @param green Green channel.
   * @param red Red channel.
   */
  void fill_bgrx(std::vector<std::uint8_t> &pixels, std::uint8_t blue, std::uint8_t green, std::uint8_t red) {
    for (std::size_t index = 0; index + 3 < pixels.size(); index += 4) {
      pixels[index] = blue;
      pixels[index + 1] = green;
      pixels[index + 2] = red;
      pixels[index + 3] = 255;
    }
  }

  /**
   * @brief Horizontal center of mass of luma in an inclusive x range.
   *
   * @param pixels BGRX frame.
   * @param width Frame width in pixels.
   * @param height Frame height in pixels.
   * @param x0 First column.
   * @param x1 One past the last column.
   * @return Luma-weighted column, or the range midpoint when the range is black.
   */
  float luma_center(const std::vector<std::uint8_t> &pixels, int width, int height, int x0, int x1) {
    double weight = 0.0;
    double moment = 0.0;
    for (int y = 0; y < height; ++y) {
      for (int x = x0; x < x1; ++x) {
        const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
        const double luma = 0.0722 * pixels[index] + 0.7152 * pixels[index + 1] + 0.2126 * pixels[index + 2];
        weight += luma;
        moment += luma * x;
      }
    }
    if (weight <= 0.0) {
      return static_cast<float>(x0 + x1) / 2.f;
    }
    return static_cast<float>(moment / weight);
  }
}  // namespace

TEST(StereoGeometryTest, LeavesCaptureUnchangedWhenDisabled) {
  stereo::settings_t settings;
  const auto geometry = stereo::negotiate(settings, 1920, 1080, 3024, 1964);
  EXPECT_EQ(geometry.encode_width, 1920);
  EXPECT_EQ(geometry.encode_height, 1080);
  EXPECT_EQ(geometry.capture_width, 1920);
  EXPECT_EQ(geometry.capture_height, 1080);
}

TEST(StereoGeometryTest, UsesFullSideBySideForWideClientFrame) {
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::convert;
  const auto geometry = stereo::negotiate(settings, 3840, 1080, 1920, 1080);
  EXPECT_EQ(geometry.resolved, stereo::layout_e::full_sbs);
  EXPECT_EQ(geometry.eye_width, 1920);
  EXPECT_EQ(geometry.eye_height, 1080);
  EXPECT_EQ(geometry.capture_width, 1920);
  EXPECT_EQ(geometry.capture_height, 1080);
  EXPECT_FALSE(geometry.top_bottom);
}

TEST(StereoGeometryTest, UsesHalfSideBySideForStandardClientFrame) {
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::convert;
  settings.layout = stereo::layout_e::full_sbs;
  const auto geometry = stereo::negotiate(settings, 1920, 1080, 1920, 1080);
  EXPECT_EQ(geometry.resolved, stereo::layout_e::half_sbs);
  EXPECT_EQ(geometry.eye_width, 960);
  EXPECT_EQ(geometry.capture_width, 1920);
  EXPECT_EQ(geometry.capture_height, 1080);
}

TEST(StereoGeometryTest, UsesFullTopBottomForTallClientFrame) {
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::convert;
  const auto geometry = stereo::negotiate(settings, 1920, 2160, 1920, 1080);
  EXPECT_EQ(geometry.resolved, stereo::layout_e::full_tb);
  EXPECT_TRUE(geometry.top_bottom);
  EXPECT_EQ(geometry.eye_width, 1920);
  EXPECT_EQ(geometry.eye_height, 1080);
  EXPECT_EQ(geometry.capture_width, 1920);
  EXPECT_EQ(geometry.capture_height, 1080);
}

TEST(StereoGeometryTest, PassthroughCapturesTheDisplay) {
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::passthrough;
  const auto geometry = stereo::negotiate(settings, 1920, 1080, 3840, 1080);
  EXPECT_EQ(geometry.resolved, stereo::layout_e::half_sbs);
  EXPECT_EQ(geometry.capture_width, 3840);
  EXPECT_EQ(geometry.capture_height, 1080);
  EXPECT_EQ(geometry.encode_width, 1920);
}

TEST(StereoConfigTest, ParsesModeLayoutDepthAndModel) {
  StereoSettingsGuard guard;
  config::apply_config_for_test(
    "stereo_mode = convert\n"
    "stereo_layout = half_tb\n"
    "stereo_depth = 40\n"
    "stereo_convergence = 25\n"
    "stereo_swap_eyes = true\n"
    "stereo_invert_depth = enabled\n"
    "stereo_depth_model = depth-anything-v2\n"
  );
  EXPECT_EQ(config::video.stereo.mode, stereo::mode_e::convert);
  EXPECT_EQ(config::video.stereo.layout, stereo::layout_e::half_tb);
  EXPECT_EQ(config::video.stereo.depth, 40);
  EXPECT_EQ(config::video.stereo.convergence, 25);
  EXPECT_TRUE(config::video.stereo.swap_eyes);
  EXPECT_TRUE(config::video.stereo.invert_depth);
  EXPECT_EQ(config::video.stereo.depth_model, stereo::depth_model_e::depth_anything_v2);

  config::apply_config_for_test("stereo_depth_model = /tmp/custom.mlpackage\n");
  EXPECT_EQ(config::video.stereo.depth_model, stereo::depth_model_e::file);
  EXPECT_EQ(config::video.stereo.depth_model_path, "/tmp/custom.mlpackage");
}

TEST(StereoConfigTest, RejectsDepthOutsideTheComfortRange) {
  StereoSettingsGuard guard;
  config::video.stereo.depth = 55;
  config::apply_config_for_test("stereo_depth = 140\n");
  EXPECT_EQ(config::video.stereo.depth, 55);
}

TEST(StereoAppTest, AppliesPerApplicationOverride) {
  const auto directory = std::filesystem::temp_directory_path() / "sunshine-stereo-app";
  std::filesystem::create_directories(directory);
  const auto path = directory / "apps.json";
  {
    std::ofstream file {path};
    file << R"json({
      "env": {},
      "apps": [
        {
          "name": "3D Desktop",
          "stereo": {
            "mode": "convert",
            "layout": "full_sbs",
            "depth": 40,
            "convergence": 15,
            "swap-eyes": true,
            "depth-model": "luma"
          }
        },
        { "name": "Desktop" }
      ]
    })json";
  }

  const auto parsed = proc::parse(path.string());
  ASSERT_TRUE(parsed);
  const auto &apps = parsed->get_apps();
  ASSERT_EQ(apps.size(), 2);
  EXPECT_TRUE(apps[0].stereo.present);
  ASSERT_TRUE(apps[0].stereo.mode);
  EXPECT_EQ(*apps[0].stereo.mode, stereo::mode_e::convert);
  ASSERT_TRUE(apps[0].stereo.depth);
  EXPECT_EQ(*apps[0].stereo.depth, 40);
  ASSERT_TRUE(apps[0].stereo.swap_eyes);
  EXPECT_TRUE(*apps[0].stereo.swap_eyes);
  ASSERT_TRUE(apps[0].stereo.depth_model);
  EXPECT_EQ(*apps[0].stereo.depth_model, stereo::depth_model_e::luma);
  EXPECT_FALSE(apps[1].stereo.present);

  stereo::settings_t settings;
  settings.mode = stereo::mode_e::off;
  settings.depth = 55;
  stereo::apply_override(settings, apps[0].stereo);
  EXPECT_EQ(settings.mode, stereo::mode_e::convert);
  EXPECT_EQ(settings.depth, 40);
  EXPECT_TRUE(settings.swap_eyes);

  std::filesystem::remove_all(directory);
}

TEST(StereoDepthFilterTest, TreatsLargerModelValuesAsFartherUntilACut) {
  stereo::depth_filter_t filter;
  const float first_raw[] = {0.f, 10.f};
  std::vector<float> dest(2);
  filter.ingest_model(first_raw, dest, false);
  EXPECT_GT(dest[0], dest[1]);

  const float nudged[] = {1.f, 9.f};
  filter.ingest_model(nudged, dest, false);
  EXPECT_GT(dest[0], dest[1]);
  EXPECT_LT(dest[0], 1.f);

  stereo::depth_filter_t cut;
  cut.ingest_model(first_raw, dest, false);
  const float reversed[] = {10.f, 0.f};
  cut.ingest_model(reversed, dest, false);
  EXPECT_LT(dest[0], dest[1]);
}

TEST(StereoComposeTest, DepthZeroDuplicatesTheFrame) {
  constexpr int src_w = 8;
  constexpr int src_h = 4;
  std::vector<std::uint8_t> src(static_cast<std::size_t>(src_w) * src_h * 4);
  for (int y = 0; y < src_h; ++y) {
    for (int x = 0; x < src_w; ++x) {
      const std::size_t index = (static_cast<std::size_t>(y) * src_w + x) * 4;
      src[index] = static_cast<std::uint8_t>(x * 20);
      src[index + 1] = static_cast<std::uint8_t>(y * 40);
      src[index + 2] = 80;
      src[index + 3] = 255;
    }
  }
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::convert;
  settings.depth = 0;
  const auto geometry = stereo::negotiate(settings, src_w * 2, src_h, src_w, src_h);
  std::vector<std::uint8_t> dst(static_cast<std::size_t>(geometry.encode_width) * geometry.encode_height * 4);
  ASSERT_TRUE(stereo::compose_bgrx(src.data(), src_w, src_h, src_w * 4, 4, dst.data(), geometry.encode_width, geometry.encode_height, geometry.encode_width * 4, settings, geometry, nullptr, 0, 0, nullptr));
  const int eye = geometry.eye_width;
  for (int y = 0; y < geometry.encode_height; ++y) {
    for (int x = 0; x < eye; ++x) {
      const std::size_t left = (static_cast<std::size_t>(y) * geometry.encode_width + x) * 4;
      const std::size_t right = (static_cast<std::size_t>(y) * geometry.encode_width + eye + x) * 4;
      EXPECT_EQ(dst[left], dst[right]);
      EXPECT_EQ(dst[left + 1], dst[right + 1]);
      EXPECT_EQ(dst[left + 2], dst[right + 2]);
    }
  }
}

TEST(StereoComposeTest, NearObjectsMoveOutward) {
  constexpr int src_w = 64;
  constexpr int src_h = 32;
  std::vector<std::uint8_t> src(static_cast<std::size_t>(src_w) * src_h * 4);
  fill_bgrx(src, 0, 0, 0);
  for (int y = 0; y < src_h; ++y) {
    for (int x = 28; x < 36; ++x) {
      const std::size_t index = (static_cast<std::size_t>(y) * src_w + x) * 4;
      src[index] = src[index + 1] = src[index + 2] = 255;
    }
  }
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::convert;
  settings.depth = 100;
  settings.convergence = 0;
  const auto geometry = stereo::negotiate(settings, src_w * 2, src_h, 0, 0);
  std::vector<std::uint8_t> dst(static_cast<std::size_t>(geometry.encode_width) * geometry.encode_height * 4);
  ASSERT_TRUE(stereo::compose_bgrx(src.data(), src_w, src_h, src_w * 4, 4, dst.data(), geometry.encode_width, geometry.encode_height, geometry.encode_width * 4, settings, geometry, nullptr, 0, 0, nullptr));
  const float left = luma_center(dst, geometry.encode_width, geometry.encode_height, 0, geometry.eye_width);
  const float right = luma_center(dst, geometry.encode_width, geometry.encode_height, geometry.eye_width, geometry.encode_width) - static_cast<float>(geometry.eye_width);
  EXPECT_LT(left, right);
}

TEST(StereoComposeTest, PassthroughKeepsEachEyeAndCanSwapThem) {
  constexpr int width = 8;
  constexpr int height = 2;
  std::vector<std::uint8_t> src(static_cast<std::size_t>(width) * height * 4);
  fill_bgrx(src, 0, 0, 0);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
      if (x < width / 2) {
        src[index + 2] = 255;
      } else {
        src[index] = 255;
      }
    }
  }
  stereo::settings_t settings;
  settings.mode = stereo::mode_e::passthrough;
  const auto geometry = stereo::negotiate(settings, width, height, width, height);
  std::vector<std::uint8_t> dst(static_cast<std::size_t>(width) * height * 4);
  ASSERT_TRUE(stereo::compose_bgrx(src.data(), width, height, width * 4, 4, dst.data(), width, height, width * 4, settings, geometry, nullptr, 0, 0, nullptr));
  EXPECT_GT(dst[2], dst[0]);
  EXPECT_GT(dst[(width / 2) * 4], dst[(width / 2) * 4 + 2]);

  settings.swap_eyes = true;
  ASSERT_TRUE(stereo::compose_bgrx(src.data(), width, height, width * 4, 4, dst.data(), width, height, width * 4, settings, geometry, nullptr, 0, 0, nullptr));
  EXPECT_GT(dst[0], dst[2]);
  EXPECT_GT(dst[(width / 2) * 4 + 2], dst[(width / 2) * 4]);
}

TEST(StereoInputTest, FoldsEitherEyeOntoTheDesktop) {
  float x = 960.f;
  float y = 540.f;
  stereo::fold_eye_coordinate(x, y, 3840.f, 1080.f, 1);
  EXPECT_FLOAT_EQ(x, 1920.f);
  EXPECT_FLOAT_EQ(y, 540.f);

  x = 2880.f;
  y = 100.f;
  stereo::fold_eye_coordinate(x, y, 3840.f, 1080.f, 1);
  EXPECT_FLOAT_EQ(x, 1920.f);

  x = 100.f;
  y = 1620.f;
  stereo::fold_eye_coordinate(x, y, 1920.f, 2160.f, 2);
  EXPECT_FLOAT_EQ(y, 1080.f);
  EXPECT_FLOAT_EQ(x, 100.f);

  x = 10.f;
  y = 20.f;
  stereo::fold_eye_coordinate(x, y, 1920.f, 1080.f, 0);
  EXPECT_FLOAT_EQ(x, 10.f);
  EXPECT_FLOAT_EQ(y, 20.f);
}
