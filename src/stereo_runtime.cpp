/**
 * @file src/stereo_runtime.cpp
 * @brief Resolve stereoscopic settings from the global config and the running app.
 */
// local includes
#include "config.h"
#include "process.h"
#include "stereo.h"

namespace stereo {
  /**
   * @brief Global settings with the running application's override applied.
   *
   * @return Settings that should drive the current stream.
   */
  settings_t effective_settings() {
    settings_t settings = config::video.stereo;
    if (const auto *app = proc::proc.current_app()) {
      apply_override(settings, app->stereo);
    }
    return settings;
  }
}  // namespace stereo
