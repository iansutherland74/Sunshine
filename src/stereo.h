/**
 * @file src/stereo.h
 * @brief Stereoscopic 3D composition shared by every capture backend.
 *
 * The encode thread always warps the latest frame. A depth model, when one is
 * installed, runs beside that thread and only replaces the depth map. That is
 * the same split Ian's IINA immersive player uses: Depth Anything is too slow
 * to block a 60 fps stream, and the side-by-side warp itself is not.
 */
#pragma once

// standard includes
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace stereo {
  /**
   * @brief How a stream turns the captured desktop into a glasses frame.
   */
  enum class mode_e {
    off,  ///< Capture and encode the desktop unchanged.
    convert,  ///< Build a left and right eye from one 2D frame.
    passthrough,  ///< The capture is already a stereo pair; scale it into the client frame.
  };

  /**
   * @brief How the two eyes are packed into the frame Moonlight asked for.
   */
  enum class layout_e {
    automatic,  ///< Full side-by-side when the client frame is wide enough, otherwise half side-by-side.
    full_sbs,  ///< Unsquashed eyes, left then right. Needs a wide client frame such as 3840x1080.
    half_sbs,  ///< Horizontally squeezed eyes packed into a 16:9 client frame.
    full_tb,  ///< Unsquashed eyes, top then bottom.
    half_tb,  ///< Vertically squeezed eyes packed into a 16:9 client frame.
  };

  /**
   * @brief Which depth signal drives 2D-to-3D conversion.
   */
  enum class depth_model_e {
    luma,  ///< Brightness plus a ground-plane gradient. Always available.
    depth_anything_v2,  ///< Depth Anything V2 Small, when a Core ML package is installed.
    depth_anything_3,  ///< Depth Anything 3 Small, when a Core ML package is installed.
    file,  ///< An explicit `.mlpackage` or `.mlmodelc` path.
  };

  /**
   * @brief Stream-wide stereoscopic settings.
   *
   * `depth` and `convergence` use the same meaning as the IINA immersive player.
   * Depth 0 duplicates the frame. Depth 100 is the strongest comfortable shift
   * (6 percent of the picture width). Convergence 0 puts mid-depth on the screen;
   * positive values pull the scene out of the screen.
   */
  struct settings_t {
    mode_e mode {mode_e::off};  ///< Conversion mode. Off leaves the pipeline untouched.
    layout_e layout {layout_e::automatic};  ///< Preferred packing. The client frame can override it.
    int depth {55};  ///< Disparity strength from 0 to 100. 55 matches IINA's standard preset.
    int convergence {0};  ///< Pop-out from -100 (behind the screen) to 100 (in front of the screen).
    bool swap_eyes {false};  ///< Exchange the left and right eyes.
    bool invert_depth {false};  ///< Treat a model value as near instead of far.
    depth_model_e depth_model {depth_model_e::depth_anything_v2};  ///< Depth source for convert mode.
    std::string depth_model_path {};  ///< Package path when `depth_model` is `file`.
  };

  /**
   * @brief Per-application replacement for the global stereoscopic settings.
   *
   * A missing field keeps the global value. `present` is set when the application
   * entry has a `stereo` object, even if every field inside it is omitted.
   */
  struct app_override_t {
    bool present {false};  ///< The application entry included a stereo object.
    std::optional<mode_e> mode;  ///< Override for `settings_t::mode`.
    std::optional<layout_e> layout;  ///< Override for `settings_t::layout`.
    std::optional<int> depth;  ///< Override for `settings_t::depth`.
    std::optional<int> convergence;  ///< Override for `settings_t::convergence`.
    std::optional<bool> swap_eyes;  ///< Override for `settings_t::swap_eyes`.
    std::optional<bool> invert_depth;  ///< Override for `settings_t::invert_depth`.
    std::optional<depth_model_e> depth_model;  ///< Override for `settings_t::depth_model`.
    std::optional<std::string> depth_model_path;  ///< Override for `settings_t::depth_model_path`.
  };

  /**
   * @brief Resolved frame geometry for one client request.
   */
  struct geometry_t {
    int encode_width {0};  ///< Width of the frame sent to the encoder, in pixels.
    int encode_height {0};  ///< Height of the frame sent to the encoder, in pixels.
    int capture_width {0};  ///< Width the capturer should produce, in pixels.
    int capture_height {0};  ///< Height the capturer should produce, in pixels.
    int eye_width {0};  ///< Width of one eye inside the encoded frame, in pixels.
    int eye_height {0};  ///< Height of one eye inside the encoded frame, in pixels.
    bool top_bottom {false};  ///< Eyes are stacked vertically.
    bool half {false};  ///< Each eye is squeezed into half of a normal frame.
    layout_e resolved {layout_e::automatic};  ///< Packing selected for this client frame.
  };

  /**
   * @brief Warp constants passed to the side-by-side shader and the CPU fallback.
   */
  struct warp_t {
    float max_shift {0.f};  ///< Maximum disparity as a fraction of the picture width.
    float convergence {0.5f};  ///< Depth value that sits on the screen. 1 is near.
    float hole_threshold {0.08f};  ///< Nearer-sample gap that counts as an occluded hole.
    int search_pixels {18};  ///< How far to walk back toward the unshifted pixel to fill a hole.
  };

  /**
   * @brief Temporal depth smoother.
   *
   * Model output is normalized and flipped so 1 means near, then blended with the
   * previous map. A large change replaces the map instead of smearing across a cut.
   * The blend is the one used by the IINA immersive player.
   */
  class depth_filter_t {
  public:
    /**
     * @brief Forget the previous depth map.
     */
    void reset();

    /**
     * @brief Blend an already-near depth map with the previous one.
     *
     * @param samples Depth samples in the range 0 to 1, where 1 is near. Updated in place.
     */
    void smooth_near(std::span<float> samples);

    /**
     * @brief Normalize a raw model map, flip far to near, and blend it.
     *
     * Depth Anything emits larger values for farther surfaces. Unless `invert` is set,
     * the stored sample is the complement, which is what the warp expects.
     *
     * @param raw Model samples, any finite range.
     * @param dest Output samples, one per raw sample. 1 means near.
     * @param invert Keep the raw polarity instead of treating larger as farther.
     */
    void ingest_model(std::span<const float> raw, std::span<float> dest, bool invert);

  private:
    std::vector<float> previous_;  ///< Last published near-depth map.
    float ema_min_ {0.f};  ///< Slow minimum of the raw model range.
    float ema_max_ {1.f};  ///< Slow maximum of the raw model range.
    bool has_range_ {false};  ///< Whether `ema_min_` and `ema_max_` have been seeded.
  };

  /**
   * @brief Parse a mode name.
   *
   * @param text Configuration text such as `disabled`, `convert`, or `passthrough`.
   * @return Parsed mode. Unknown text selects `off`.
   */
  mode_e mode_from_view(std::string_view text);

  /**
   * @brief Parse a layout name.
   *
   * @param text Configuration text such as `auto`, `full_sbs`, or `half_tb`.
   * @return Parsed layout. Unknown text selects `automatic`.
   */
  layout_e layout_from_view(std::string_view text);

  /**
   * @brief Parse a depth-model name or a package path.
   *
   * @param text `luma`, `depth-anything-v2`, `depth-anything-3`, or a filesystem path.
   * @param settings Settings object whose model fields are updated.
   */
  void depth_model_from_view(std::string_view text, settings_t &settings);

  /**
   * @brief Text form of a mode, suitable for a log line or a config file.
   *
   * @param mode Mode to describe.
   * @return Stable configuration spelling.
   */
  std::string_view mode_text(mode_e mode);

  /**
   * @brief Text form of a layout, suitable for a log line or a config file.
   *
   * @param layout Layout to describe.
   * @return Stable configuration spelling.
   */
  std::string_view layout_text(layout_e layout);

  /**
   * @brief Text form of a depth model, or the configured path.
   *
   * @param settings Settings whose model is described.
   * @return `luma`, a model name, or the package path.
   */
  std::string depth_model_text(const settings_t &settings);

  /**
   * @brief Copy override fields onto a settings object.
   *
   * @param settings Settings to update.
   * @param override_settings Fields that replace the matching global values.
   */
  void apply_override(settings_t &settings, const app_override_t &override_settings);

  /**
   * @brief Global settings with the running application's override applied.
   *
   * @return Settings that should drive the current stream.
   */
  settings_t effective_settings();

  /**
   * @brief Choose capture and eye sizes for a client frame.
   *
   * The encoded size is the size Moonlight requested. A wide frame such as
   * 3840x1080 is full side-by-side. A 1920x1080 frame is half side-by-side.
   * Convert mode captures one 2D view, not the doubled output, so the desktop
   * is not stretched before the warp.
   *
   * @param settings Active stereoscopic settings.
   * @param client_width Width requested by the client, in pixels.
   * @param client_height Height requested by the client, in pixels.
   * @param display_width Native display width, in pixels. Zero when it is unknown.
   * @param display_height Native display height, in pixels. Zero when it is unknown.
   * @return Geometry for capture and encode. When stereo is off, capture matches the client.
   */
  geometry_t negotiate(const settings_t &settings, int client_width, int client_height, int display_width, int display_height);

  /**
   * @brief Disparity parameters for a settings object.
   *
   * @param settings Active stereoscopic settings.
   * @return Shift, convergence, and hole-fill limits.
   */
  warp_t make_warp(const settings_t &settings);

  /**
   * @brief Fold a coordinate that spans both eyes back onto one eye, then across the full frame.
   *
   * Absolute input from Moonlight covers the whole stereo frame. Each eye shows the
   * same desktop, so a point in either eye maps to the same place on that desktop.
   *
   * @param x Horizontal coordinate, updated in place. `width` is the full range.
   * @param y Vertical coordinate, updated in place. `height` is the full range.
   * @param width Full-frame width in the same units as `x`.
   * @param height Full-frame height in the same units as `y`.
   * @param stereo_view 1 for side-by-side, 2 for top-bottom, 0 to leave the point alone.
   */
  void fold_eye_coordinate(float &x, float &y, float width, float height, int stereo_view);

  /**
   * @brief Build a luminance depth map where 1 is near.
   *
   * @param src Packed BGRX or NV12 bytes.
   * @param src_w Source width in pixels.
   * @param src_h Source height in pixels.
   * @param src_pitch Bytes between source rows.
   * @param src_pixel_pitch Bytes per pixel. 4 is BGRX and 1 is NV12.
   * @param dest Output samples, one per source pixel. 1 means near.
   * @return False when the source format or dimensions cannot be read.
   */
  bool luma_depth(const std::uint8_t *src, int src_w, int src_h, int src_pitch, int src_pixel_pitch, std::span<float> dest);

  /**
   * @brief Compose a side-by-side or top-bottom BGRX frame.
   *
   * `depth` is optional. When it is null and the mode is convert, luminance depth
   * is built from the source and, if `filter` is set, smoothed. Passthrough ignores
   * depth and splits the source in half.
   *
   * @param src Source bytes.
   * @param src_w Source width in pixels.
   * @param src_h Source height in pixels.
   * @param src_pitch Bytes between source rows.
   * @param src_pixel_pitch Bytes per source pixel. 4 is BGRX and 1 is NV12.
   * @param dst Destination BGRX bytes.
   * @param dst_w Destination width in pixels.
   * @param dst_h Destination height in pixels.
   * @param dst_pitch Bytes between destination rows.
   * @param settings Active stereoscopic settings.
   * @param geometry Packing selected for the destination frame.
   * @param depth Optional near-depth samples, row-major. Null builds luminance depth.
   * @param depth_w Width of `depth` in samples.
   * @param depth_h Height of `depth` in samples.
   * @param filter Optional smoother for generated luminance depth.
   * @return False when the frame cannot be composed.
   */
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
  );
}  // namespace stereo
