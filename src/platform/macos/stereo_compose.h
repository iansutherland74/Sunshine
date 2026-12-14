/**
 * @file src/platform/macos/stereo_compose.h
 * @brief Metal side-by-side warp and optional Core ML depth for macOS capture.
 */
#pragma once

// platform includes
#include <CoreVideo/CoreVideo.h>

// local includes
#include "src/stereo.h"

namespace platf::macos {
  /**
   * @brief Pack a captured frame into a BGRA side-by-side or top-bottom buffer.
   *
   * The returned buffer is retained. The caller releases it. Depth Anything, when a
   * package is installed, is updated on a background thread and never blocks this call.
   * Until a model map exists, the warp uses luminance depth.
   *
   * @param src Captured pixel buffer, normally 32-bit BGRA.
   * @param settings Active stereoscopic settings.
   * @param encode_width Client frame width in pixels.
   * @param encode_height Client frame height in pixels.
   * @return Retained BGRA buffer of `encode_width` by `encode_height`, or null on failure.
   */
  CVPixelBufferRef compose_stereo_bgra(CVPixelBufferRef src, const stereo::settings_t &settings, int encode_width, int encode_height);
}  // namespace platf::macos
