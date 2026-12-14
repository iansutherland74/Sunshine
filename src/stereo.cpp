/**
 * @file src/stereo.cpp
 * @brief Stereoscopic geometry, depth, and side-by-side composition.
 */
// standard includes
#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

// local includes
#include "stereo.h"

namespace {
  using namespace std::literals;

  /**
   * @brief Lowercase an ASCII configuration token.
   *
   * @param text Raw configuration text.
   * @return Lowercase copy with hyphens treated as underscores.
   */
  std::string normalize_token(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char ch : text) {
      if (ch == '-') {
        out.push_back('_');
      } else {
        out.push_back(static_cast<char>(std::tolower(ch)));
      }
    }
    return out;
  }

  /**
   * @brief Force a positive even dimension of at least 2.
   *
   * @param value Raw pixel count.
   * @return Even pixel count.
   */
  int even_dim(int value) {
    if (value < 2) {
      return 2;
    }
    return value & ~1;
  }

  /**
   * @brief Report whether a client frame is wide enough for two unsqueezed eyes.
   *
   * @param width Client width in pixels.
   * @param height Client height in pixels.
   * @return True for a frame at least 3:1, such as 3840x1080.
   */
  bool wide_frame(int width, int height) {
    return height > 0 && width * 10 >= height * 30;
  }

  /**
   * @brief Report whether a client frame is taller than it is wide.
   *
   * @param width Client width in pixels.
   * @param height Client height in pixels.
   * @return True for a portrait or full top-bottom frame such as 1920x2160.
   */
  bool tall_frame(int width, int height) {
    return width > 0 && height > width;
  }

  /**
   * @brief Select the packing that fits the client frame.
   *
   * @param preferred Layout requested in configuration.
   * @param width Client width in pixels.
   * @param height Client height in pixels.
   * @return Layout that can actually be packed into the client frame.
   */
  stereo::layout_e resolve_layout(stereo::layout_e preferred, int width, int height) {
    const bool wide = wide_frame(width, height);
    const bool tall = tall_frame(width, height);
    const bool want_tb = preferred == stereo::layout_e::full_tb || preferred == stereo::layout_e::half_tb;
    if (wide) {
      return stereo::layout_e::full_sbs;
    }
    if (tall && (preferred == stereo::layout_e::automatic || want_tb)) {
      return stereo::layout_e::full_tb;
    }
    if (want_tb) {
      return stereo::layout_e::half_tb;
    }
    return stereo::layout_e::half_sbs;
  }

  /**
   * @brief One BGR sample.
   */
  struct bgr_t {
    float b;  ///< Blue channel, 0 to 255.
    float g;  ///< Green channel, 0 to 255.
    float r;  ///< Red channel, 0 to 255.
  };

  /**
   * @brief Read one BGRX pixel.
   *
   * @param pixel Pointer to a 4-byte pixel.
   * @return Channels in the range 0 to 255.
   */
  bgr_t load_bgrx(const std::uint8_t *pixel) {
    return {static_cast<float>(pixel[0]), static_cast<float>(pixel[1]), static_cast<float>(pixel[2])};
  }

  /**
   * @brief Convert one NV12 sample to BGR.
   *
   * @param src Start of the NV12 buffer.
   * @param src_w Source width in pixels.
   * @param src_h Source height in pixels.
   * @param src_pitch Bytes between luma rows.
   * @param x Sample column.
   * @param y Sample row.
   * @return Approximate BGR in the range 0 to 255.
   */
  bgr_t load_nv12(const std::uint8_t *src, int src_w, int src_h, int src_pitch, int x, int y) {
    const int cx = std::clamp(x, 0, src_w - 1);
    const int cy = std::clamp(y, 0, src_h - 1);
    const int luma = src[cy * src_pitch + cx];
    const std::uint8_t *uv = src + static_cast<std::size_t>(src_pitch) * src_h;
    const int uv_x = cx & ~1;
    const int uv_y = cy / 2;
    const std::uint8_t *chroma = uv + static_cast<std::size_t>(uv_y) * src_pitch + uv_x;
    const int c = luma - 16;
    const int d = static_cast<int>(chroma[0]) - 128;
    const int e = static_cast<int>(chroma[1]) - 128;
    const auto channel = [](int value) {
      return static_cast<float>(std::clamp(value, 0, 255));
    };
    return {
      channel((298 * c + 516 * d + 128) >> 8),
      channel((298 * c - 100 * d - 208 * e + 128) >> 8),
      channel((298 * c + 409 * e + 128) >> 8),
    };
  }

  /**
   * @brief Bilinear BGR sample from a packed frame.
   *
   * @param src Source bytes.
   * @param src_w Source width in pixels.
   * @param src_h Source height in pixels.
   * @param src_pitch Bytes between rows.
   * @param src_pixel_pitch 4 for BGRX and 1 for NV12.
   * @param u Horizontal position from 0 to 1.
   * @param v Vertical position from 0 to 1, top to bottom.
   * @return Interpolated BGR.
   */
  bgr_t sample_bgr(const std::uint8_t *src, int src_w, int src_h, int src_pitch, int src_pixel_pitch, float u, float v) {
    const float x = std::clamp(u, 0.f, 1.f) * static_cast<float>(src_w - 1);
    const float y = std::clamp(v, 0.f, 1.f) * static_cast<float>(src_h - 1);
    const int x0 = static_cast<int>(x);
    const int y0 = static_cast<int>(y);
    const int x1 = std::min(x0 + 1, src_w - 1);
    const int y1 = std::min(y0 + 1, src_h - 1);
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const auto at = [&](int px, int py) {
      if (src_pixel_pitch == 1) {
        return load_nv12(src, src_w, src_h, src_pitch, px, py);
      }
      return load_bgrx(src + static_cast<std::size_t>(py) * src_pitch + static_cast<std::size_t>(px) * 4);
    };
    const bgr_t p00 = at(x0, y0);
    const bgr_t p10 = at(x1, y0);
    const bgr_t p01 = at(x0, y1);
    const bgr_t p11 = at(x1, y1);
    const auto mix = [&](float a, float b, float c, float d) {
      const float top = a + (b - a) * fx;
      const float bottom = c + (d - c) * fx;
      return top + (bottom - top) * fy;
    };
    return {mix(p00.b, p10.b, p01.b, p11.b), mix(p00.g, p10.g, p01.g, p11.g), mix(p00.r, p10.r, p01.r, p11.r)};
  }

  /**
   * @brief Rec. 709 luma of a BGR sample, from 0 to 1.
   *
   * @param pixel BGR sample in the range 0 to 255.
   * @return Luma from 0 to 1.
   */
  float luma_of(const bgr_t &pixel) {
    return (0.0722f * pixel.b + 0.7152f * pixel.g + 0.2126f * pixel.r) / 255.f;
  }

  /**
   * @brief Bilinear sample of a normalized depth map.
   *
   * @param depth Row-major samples. 1 means near.
   * @param width Map width.
   * @param height Map height.
   * @param u Horizontal position from 0 to 1.
   * @param v Vertical position from 0 to 1.
   * @return Interpolated depth.
   */
  float sample_depth(const float *depth, int width, int height, float u, float v) {
    const float x = std::clamp(u, 0.f, 1.f) * static_cast<float>(width - 1);
    const float y = std::clamp(v, 0.f, 1.f) * static_cast<float>(height - 1);
    const int x0 = static_cast<int>(x);
    const int y0 = static_cast<int>(y);
    const int x1 = std::min(x0 + 1, width - 1);
    const int y1 = std::min(y0 + 1, height - 1);
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const float p00 = depth[y0 * width + x0];
    const float p10 = depth[y0 * width + x1];
    const float p01 = depth[y1 * width + x0];
    const float p11 = depth[y1 * width + x1];
    const float top = p00 + (p10 - p00) * fx;
    const float bottom = p01 + (p11 - p01) * fx;
    return top + (bottom - top) * fy;
  }

  /**
   * @brief Write one BGRX pixel from a floating sample.
   *
   * @param dst Destination pixel.
   * @param pixel BGR sample.
   */
  void store_bgrx(std::uint8_t *dst, const bgr_t &pixel) {
    const auto channel = [](float value) {
      return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(value)), 0, 255));
    };
    dst[0] = channel(pixel.b);
    dst[1] = channel(pixel.g);
    dst[2] = channel(pixel.r);
    dst[3] = 255;
  }

  /**
   * @brief Mean absolute difference, sampled so a large map stays cheap.
   *
   * @param left First map.
   * @param right Second map of the same length.
   * @return Mean absolute difference.
   */
  float mean_delta(std::span<const float> left, std::span<const float> right) {
    const int step = std::max(static_cast<int>(left.size() / 4096), 1);
    float accum = 0.f;
    int samples = 0;
    for (std::size_t index = 0; index < left.size(); index += static_cast<std::size_t>(step)) {
      accum += std::fabs(left[index] - right[index]);
      ++samples;
    }
    return accum / static_cast<float>(std::max(samples, 1));
  }

  /**
   * @brief Blend one near-depth sample toward the previous sample.
   *
   * @param current New sample, already near-depth.
   * @param previous Previous sample.
   * @return Blended sample.
   */
  float blend_near(float current, float previous) {
    constexpr float alpha = 0.42f;
    const float safe_current = std::max(current, 1e-4f);
    const float safe_previous = std::max(previous, 1e-4f);
    const float blended = safe_previous * std::pow(safe_current / safe_previous, alpha);
    return std::clamp(blended, 0.f, 1.f);
  }
}  // namespace

namespace stereo {
  void depth_filter_t::reset() {
    previous_.clear();
    ema_min_ = 0.f;
    ema_max_ = 1.f;
    has_range_ = false;
  }

  void depth_filter_t::smooth_near(std::span<float> samples) {
    if (samples.empty()) {
      return;
    }
    if (previous_.size() != samples.size()) {
      previous_.assign(samples.begin(), samples.end());
      return;
    }
    if (mean_delta(samples, previous_) > 0.28f) {
      previous_.assign(samples.begin(), samples.end());
      return;
    }
    for (std::size_t index = 0; index < samples.size(); ++index) {
      const float blended = blend_near(samples[index], previous_[index]);
      samples[index] = blended;
      previous_[index] = blended;
    }
  }

  void depth_filter_t::ingest_model(std::span<const float> raw, std::span<float> dest, bool invert) {
    if (raw.empty() || dest.size() != raw.size()) {
      return;
    }
    float lo = std::numeric_limits<float>::infinity();
    float hi = -std::numeric_limits<float>::infinity();
    const int step = std::max(static_cast<int>(raw.size() / 4096), 1);
    for (std::size_t index = 0; index < raw.size(); index += static_cast<std::size_t>(step)) {
      const float value = raw[index];
      if (std::isfinite(value)) {
        lo = std::min(lo, value);
        hi = std::max(hi, value);
      }
    }
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
      if (!previous_.empty() && previous_.size() == dest.size()) {
        std::copy(previous_.begin(), previous_.end(), dest.begin());
      }
      return;
    }
    if (!has_range_) {
      ema_min_ = lo;
      ema_max_ = hi;
      has_range_ = true;
    } else {
      const float span = std::max(ema_max_ - ema_min_, 1e-4f);
      const float overlap = std::min(hi, ema_max_) - std::max(lo, ema_min_);
      if (overlap < 0.15f * span) {
        ema_min_ = lo;
        ema_max_ = hi;
      } else {
        ema_min_ = ema_min_ * 0.9f + lo * 0.1f;
        ema_max_ = ema_max_ * 0.9f + hi * 0.1f;
      }
    }
    const float span = std::max(ema_max_ - ema_min_, 1e-4f);
    for (std::size_t index = 0; index < raw.size(); ++index) {
      const float value = std::isfinite(raw[index]) ? raw[index] : ema_min_;
      const float unit = std::clamp((value - ema_min_) / span, 0.f, 1.f);
      dest[index] = invert ? unit : 1.f - unit;
    }
    smooth_near(dest);
  }

  mode_e mode_from_view(std::string_view text) {
    const auto token = normalize_token(text);
    if (token == "convert" || token == "2d_to_3d" || token == "2dto3d") {
      return mode_e::convert;
    }
    if (token == "passthrough" || token == "sbs" || token == "side_by_side") {
      return mode_e::passthrough;
    }
    return mode_e::off;
  }

  layout_e layout_from_view(std::string_view text) {
    const auto token = normalize_token(text);
    if (token == "full_sbs" || token == "full") {
      return layout_e::full_sbs;
    }
    if (token == "half_sbs" || token == "hsbs" || token == "half") {
      return layout_e::half_sbs;
    }
    if (token == "full_tb" || token == "top_bottom" || token == "tb") {
      return layout_e::full_tb;
    }
    if (token == "half_tb" || token == "half_top_bottom") {
      return layout_e::half_tb;
    }
    return layout_e::automatic;
  }

  void depth_model_from_view(std::string_view text, settings_t &settings) {
    const auto token = normalize_token(text);
    if (text.empty() || token == "luma" || token == "heuristic") {
      settings.depth_model = depth_model_e::luma;
      settings.depth_model_path.clear();
      return;
    }
    if (token == "depth_anything_v2" || token == "depth_anything" || token == "v2") {
      settings.depth_model = depth_model_e::depth_anything_v2;
      settings.depth_model_path.clear();
      return;
    }
    if (token == "depth_anything_3" || token == "depth_anything_v3" || token == "da3" || token == "v3") {
      settings.depth_model = depth_model_e::depth_anything_3;
      settings.depth_model_path.clear();
      return;
    }
    settings.depth_model = depth_model_e::file;
    settings.depth_model_path = std::string {text};
  }

  std::string_view mode_text(mode_e mode) {
    switch (mode) {
      case mode_e::convert:
        return "convert";
      case mode_e::passthrough:
        return "passthrough";
      case mode_e::off:
        return "disabled";
    }
    return "disabled";
  }

  std::string_view layout_text(layout_e layout) {
    switch (layout) {
      case layout_e::full_sbs:
        return "full_sbs";
      case layout_e::half_sbs:
        return "half_sbs";
      case layout_e::full_tb:
        return "full_tb";
      case layout_e::half_tb:
        return "half_tb";
      case layout_e::automatic:
        return "auto";
    }
    return "auto";
  }

  std::string depth_model_text(const settings_t &settings) {
    switch (settings.depth_model) {
      case depth_model_e::luma:
        return "luma";
      case depth_model_e::depth_anything_v2:
        return "depth-anything-v2";
      case depth_model_e::depth_anything_3:
        return "depth-anything-3";
      case depth_model_e::file:
        return settings.depth_model_path;
    }
    return "luma";
  }

  void apply_override(settings_t &settings, const app_override_t &override_settings) {
    if (!override_settings.present) {
      return;
    }
    if (override_settings.mode) {
      settings.mode = *override_settings.mode;
    }
    if (override_settings.layout) {
      settings.layout = *override_settings.layout;
    }
    if (override_settings.depth) {
      settings.depth = std::clamp(*override_settings.depth, 0, 100);
    }
    if (override_settings.convergence) {
      settings.convergence = std::clamp(*override_settings.convergence, -100, 100);
    }
    if (override_settings.swap_eyes) {
      settings.swap_eyes = *override_settings.swap_eyes;
    }
    if (override_settings.invert_depth) {
      settings.invert_depth = *override_settings.invert_depth;
    }
    if (override_settings.depth_model) {
      settings.depth_model = *override_settings.depth_model;
    }
    if (override_settings.depth_model_path) {
      settings.depth_model_path = *override_settings.depth_model_path;
    }
  }

  geometry_t negotiate(const settings_t &settings, int client_width, int client_height, int display_width, int display_height) {
    geometry_t geometry;
    geometry.encode_width = std::max(client_width, 0);
    geometry.encode_height = std::max(client_height, 0);
    if (settings.mode == mode_e::off || geometry.encode_width < 2 || geometry.encode_height < 2) {
      geometry.capture_width = geometry.encode_width;
      geometry.capture_height = geometry.encode_height;
      geometry.eye_width = geometry.encode_width;
      geometry.eye_height = geometry.encode_height;
      return geometry;
    }

    geometry.resolved = resolve_layout(settings.layout, geometry.encode_width, geometry.encode_height);
    geometry.top_bottom = geometry.resolved == layout_e::full_tb || geometry.resolved == layout_e::half_tb;
    geometry.half = geometry.resolved == layout_e::half_sbs || geometry.resolved == layout_e::half_tb;
    if (geometry.top_bottom) {
      geometry.eye_width = geometry.encode_width;
      geometry.eye_height = std::max(geometry.encode_height / 2, 1);
    } else {
      geometry.eye_width = std::max(geometry.encode_width / 2, 1);
      geometry.eye_height = geometry.encode_height;
    }

    if (settings.mode == mode_e::passthrough) {
      if (display_width >= 2 && display_height >= 2) {
        geometry.capture_width = even_dim(display_width);
        geometry.capture_height = even_dim(display_height);
      } else {
        geometry.capture_width = even_dim(geometry.encode_width);
        geometry.capture_height = even_dim(geometry.encode_height);
      }
      return geometry;
    }

    int view_w = geometry.eye_width;
    int view_h = geometry.eye_height;
    if (geometry.resolved == layout_e::half_sbs) {
      view_w = geometry.eye_width * 2;
    } else if (geometry.resolved == layout_e::half_tb) {
      view_h = geometry.eye_height * 2;
    }
    if (display_width >= 2 && display_height >= 2) {
      int cap_w = 0;
      int cap_h = 0;
      if (!geometry.top_bottom) {
        cap_h = even_dim(view_h);
        cap_w = even_dim(static_cast<int>(std::llround(static_cast<double>(cap_h) * display_width / display_height)));
      } else {
        cap_w = even_dim(view_w);
        cap_h = even_dim(static_cast<int>(std::llround(static_cast<double>(cap_w) * display_height / display_width)));
      }
      if (cap_w > display_width || cap_h > display_height) {
        cap_w = even_dim(display_width);
        cap_h = even_dim(display_height);
      }
      geometry.capture_width = cap_w;
      geometry.capture_height = cap_h;
    } else {
      geometry.capture_width = even_dim(view_w);
      geometry.capture_height = even_dim(view_h);
    }
    return geometry;
  }

  warp_t make_warp(const settings_t &settings) {
    warp_t warp;
    const float strength = std::clamp(settings.depth, 0, 100) / 100.f;
    warp.max_shift = settings.depth <= 0 ? 0.f : 0.006f + strength * 0.054f;
    const float pop = std::clamp(settings.convergence, -100, 100) / 100.f;
    warp.convergence = 0.5f - pop * 0.5f;
    return warp;
  }

  void fold_eye_coordinate(float &x, float &y, float width, float height, int stereo_view) {
    if (stereo_view == 1 && width > 0.f) {
      const float half = width * 0.5f;
      if (x >= half) {
        x -= half;
      }
      x = std::clamp(x * 2.f, 0.f, width);
    } else if (stereo_view == 2 && height > 0.f) {
      const float half = height * 0.5f;
      if (y >= half) {
        y -= half;
      }
      y = std::clamp(y * 2.f, 0.f, height);
    }
  }

  bool luma_depth(const std::uint8_t *src, int src_w, int src_h, int src_pitch, int src_pixel_pitch, std::span<float> dest) {
    if (!src || src_w < 1 || src_h < 1 || src_pitch < src_w || dest.size() < static_cast<std::size_t>(src_w) * src_h) {
      return false;
    }
    if (src_pixel_pitch != 1 && src_pixel_pitch != 4) {
      return false;
    }
    for (int y = 0; y < src_h; ++y) {
      const float vertical = (static_cast<float>(y) + 0.5f) / static_cast<float>(src_h);
      for (int x = 0; x < src_w; ++x) {
        const bgr_t pixel = src_pixel_pitch == 1 ?
                              load_nv12(src, src_w, src_h, src_pitch, x, y) :
                              load_bgrx(src + static_cast<std::size_t>(y) * src_pitch + static_cast<std::size_t>(x) * 4);
        const float near = std::clamp(0.72f * luma_of(pixel) + 0.28f * vertical, 0.f, 1.f);
        dest[static_cast<std::size_t>(y) * src_w + x] = near;
      }
    }
    return true;
  }

  bool compose_bgrx(
    const std::uint8_t *src,
    int src_w,
    int src_h,
    int src_pitch,
    int src_pixel_pitch,
    std::uint8_t *dst,
    int dst_w,
    int dst_h,
    int dst_pitch,
    const settings_t &settings,
    const geometry_t &geometry,
    const float *depth,
    int depth_w,
    int depth_h,
    depth_filter_t *filter
  ) {
    if (settings.mode == mode_e::off || !src || !dst || src_w < 2 || src_h < 2 || dst_w < 2 || dst_h < 2) {
      return false;
    }
    if (src_pixel_pitch != 1 && src_pixel_pitch != 4) {
      return false;
    }
    if (src_pitch < (src_pixel_pitch == 1 ? src_w : src_w * 4) || dst_pitch < dst_w * 4) {
      return false;
    }

    std::vector<float> generated;
    const float *depth_samples = depth;
    int map_w = depth_w;
    int map_h = depth_h;
    if (settings.mode == mode_e::convert && (depth_samples == nullptr || map_w < 1 || map_h < 1)) {
      generated.resize(static_cast<std::size_t>(src_w) * src_h);
      if (!luma_depth(src, src_w, src_h, src_pitch, src_pixel_pitch, generated)) {
        return false;
      }
      if (filter != nullptr) {
        filter->smooth_near(generated);
      }
      depth_samples = generated.data();
      map_w = src_w;
      map_h = src_h;
    }

    const warp_t warp = make_warp(settings);
    const bool top_bottom = geometry.top_bottom;
    const int eye_w = std::max(geometry.eye_width, 1);
    const int eye_h = std::max(geometry.eye_height, 1);
    const bool passthrough = settings.mode == mode_e::passthrough;

    for (int y = 0; y < dst_h; ++y) {
      std::uint8_t *row = dst + static_cast<std::size_t>(y) * dst_pitch;
      for (int x = 0; x < dst_w; ++x) {
        bool left_eye = true;
        float local_x = 0.f;
        float local_y = 0.f;
        if (top_bottom) {
          const bool top_eye = y < eye_h;
          const int origin = top_eye ? 0 : eye_h;
          const int span = std::max(top_eye ? eye_h : dst_h - eye_h, 1);
          local_y = (static_cast<float>(y - origin) + 0.5f) / static_cast<float>(span);
          local_x = (static_cast<float>(x) + 0.5f) / static_cast<float>(dst_w);
          left_eye = top_eye;
        } else {
          const bool left = x < eye_w;
          const int origin = left ? 0 : eye_w;
          const int span = std::max(left ? eye_w : dst_w - eye_w, 1);
          local_x = (static_cast<float>(x - origin) + 0.5f) / static_cast<float>(span);
          local_y = (static_cast<float>(y) + 0.5f) / static_cast<float>(dst_h);
          left_eye = left;
        }
        if (settings.swap_eyes) {
          left_eye = !left_eye;
        }
        local_x = std::clamp(local_x, 0.f, 1.f);
        local_y = std::clamp(local_y, 0.f, 1.f);

        float src_u = local_x;
        float src_v = local_y;
        if (passthrough) {
          if (top_bottom) {
            src_v = left_eye ? local_y * 0.5f : 0.5f + local_y * 0.5f;
          } else {
            src_u = left_eye ? local_x * 0.5f : 0.5f + local_x * 0.5f;
          }
        } else if (depth_samples != nullptr && warp.max_shift > 0.f) {
          const float near = sample_depth(depth_samples, map_w, map_h, local_x, local_y);
          const float shift = (near - warp.convergence) * warp.max_shift;
          float shifted = left_eye ? local_x + shift : local_x - shift;
          const bool in_range = shifted >= 0.f && shifted <= 1.f;
          float sample_x = std::clamp(shifted, 0.f, 1.f);
          if (in_range) {
            const float sampled_near = sample_depth(depth_samples, map_w, map_h, sample_x, local_y);
            if (sampled_near > near + warp.hole_threshold) {
              const float direction = left_eye ? -1.f : 1.f;
              const float step = 1.f / static_cast<float>(std::max(src_w, 1));
              for (int hop = 1; hop <= warp.search_pixels; ++hop) {
                const float candidate_x = shifted + direction * step * static_cast<float>(hop);
                if (candidate_x < 0.f || candidate_x > 1.f) {
                  break;
                }
                const float candidate = sample_depth(depth_samples, map_w, map_h, candidate_x, local_y);
                if (candidate <= near + warp.hole_threshold) {
                  sample_x = candidate_x;
                  break;
                }
              }
            }
          }
          src_u = sample_x;
        }

        store_bgrx(row + static_cast<std::size_t>(x) * 4, sample_bgr(src, src_w, src_h, src_pitch, src_pixel_pitch, src_u, src_v));
      }
    }
    return true;
  }
}  // namespace stereo
