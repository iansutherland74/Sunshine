/**
 * @file src/platform/macos/stereo_compose.mm
 * @brief GPU stereo warp, with Depth Anything running beside the encode thread.
 *
 * Depth Anything V2 Small takes about 25 to 35 ms on an M-series Neural Engine, so a
 * 60 fps stream cannot wait for it. Each captured frame is warped immediately from the
 * newest depth map. The network fills the next map on the Neural Engine, which leaves
 * the GPU free for VideoToolbox.
 */
// standard includes
#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

// platform includes
#import <CoreImage/CoreImage.h>
#import <CoreML/CoreML.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

// local includes
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/platform/macos/stereo_compose.h"
#include "src/stereo.h"

namespace {
  using namespace std::literals;

  /**
   * @brief Constants for the side-by-side compute kernel.
   */
  struct stereo_uniforms_t {
    float max_shift;  ///< Maximum disparity as a fraction of picture width.
    float convergence;  ///< Depth value that sits on the screen. 1 is near.
    float hole_threshold;  ///< Nearer-sample gap that counts as a hole.
    float swap_eyes;  ///< Nonzero to exchange the eyes.
    float passthrough;  ///< Nonzero when the source is already a stereo pair.
    float top_bottom;  ///< Nonzero when the eyes are stacked.
    float search_pixels;  ///< Hole-fill search distance in source pixels.
    float use_model;  ///< Nonzero to sample the depth texture instead of luminance.
  };

  /**
   * @brief Side-by-side kernel. Luminance is the stand-in until a model map arrives.
   *
   * ScreenCaptureKit textures are top-down, so v = 0 is the first row.
   */
  const char *kStereoShader = R"msl(
#include <metal_stdlib>
using namespace metal;

struct StereoUniforms {
  float maxShift;
  float convergence;
  float holeThreshold;
  float swapEyes;
  float passthrough;
  float topBottom;
  float searchPixels;
  float useModel;
};

static float lumaNear(float3 color, float localY) {
  float luma = dot(color, float3(0.2126, 0.7152, 0.0722));
  return clamp(0.72 * luma + 0.28 * localY, 0.0, 1.0);
}

kernel void stereoPack(
  texture2d<float, access::sample> colorTex [[texture(0)]],
  texture2d<float, access::sample> depthTex [[texture(1)]],
  texture2d<float, access::write> outTex [[texture(2)]],
  constant StereoUniforms &params [[buffer(0)]],
  uint2 gid [[thread_position_in_grid]]
) {
  const uint width = outTex.get_width();
  const uint height = outTex.get_height();
  if (gid.x >= width || gid.y >= height || width < 2 || height < 2) {
    return;
  }
  constexpr sampler linear(coord::normalized, address::clamp_to_edge, filter::linear);
  bool leftEye = true;
  float localX = 0.0;
  float localY = 0.0;
  if (params.topBottom > 0.5) {
    const uint eyeH = height / 2;
    const bool top = gid.y < eyeH;
    const uint origin = top ? 0u : eyeH;
    const uint span = max(top ? eyeH : height - eyeH, 1u);
    localY = (float(gid.y - origin) + 0.5) / float(span);
    localX = (float(gid.x) + 0.5) / float(width);
    leftEye = top;
  } else {
    const uint eyeW = width / 2;
    const bool left = gid.x < eyeW;
    const uint origin = left ? 0u : eyeW;
    const uint span = max(left ? eyeW : width - eyeW, 1u);
    localX = (float(gid.x - origin) + 0.5) / float(span);
    localY = (float(gid.y) + 0.5) / float(height);
    leftEye = left;
  }
  if (params.swapEyes > 0.5) {
    leftEye = !leftEye;
  }
  localX = clamp(localX, 0.0, 1.0);
  localY = clamp(localY, 0.0, 1.0);

  float srcU = localX;
  float srcV = localY;
  if (params.passthrough > 0.5) {
    if (params.topBottom > 0.5) {
      srcV = leftEye ? localY * 0.5 : 0.5 + localY * 0.5;
    } else {
      srcU = leftEye ? localX * 0.5 : 0.5 + localX * 0.5;
    }
  } else if (params.maxShift > 0.0) {
    float near = params.useModel > 0.5 ? depthTex.sample(linear, float2(localX, localY)).r : lumaNear(colorTex.sample(linear, float2(localX, localY)).rgb, localY);
    const float shift = (near - params.convergence) * params.maxShift;
    const float shifted = leftEye ? localX + shift : localX - shift;
    const bool inRange = shifted >= 0.0 && shifted <= 1.0;
    float sampleX = clamp(shifted, 0.0, 1.0);
    if (inRange) {
      float sampledNear = params.useModel > 0.5 ? depthTex.sample(linear, float2(sampleX, localY)).r : lumaNear(colorTex.sample(linear, float2(sampleX, localY)).rgb, localY);
      if (sampledNear > near + params.holeThreshold) {
        const float direction = leftEye ? -1.0 : 1.0;
        const float step = 1.0 / max(float(colorTex.get_width()), 1.0);
        const int limit = clamp(int(params.searchPixels), 1, 24);
        for (int hop = 1; hop <= 24; ++hop) {
          if (hop > limit) {
            break;
          }
          const float candidateX = shifted + direction * step * float(hop);
          if (candidateX < 0.0 || candidateX > 1.0) {
            break;
          }
          const float candidate = params.useModel > 0.5 ? depthTex.sample(linear, float2(candidateX, localY)).r : lumaNear(colorTex.sample(linear, float2(candidateX, localY)).rgb, localY);
          if (candidate <= near + params.holeThreshold) {
            sampleX = candidateX;
            break;
          }
        }
      }
    }
    srcU = sampleX;
  }

  float4 color = colorTex.sample(linear, float2(srcU, srcV));
  color.a = 1.0;
  outTex.write(color, gid);
}
)msl";

  /**
   * @brief Convert a Core ML half-precision sample to float.
   *
   * @param bits IEEE-754 binary16 bits.
   * @return The same value as a 32-bit float.
   */
  float float_from_half(std::uint16_t bits) {
    _Float16 value;
    std::memcpy(&value, &bits, sizeof(value));
    return static_cast<float>(value);
  }

  /**
   * @brief Directories that may hold a Depth Anything package.
   *
   * Ian's IINA install is included so a package downloaded for that player is reused.
   *
   * @return Directories searched in order.
   */
  std::vector<std::filesystem::path> model_directories() {
    std::vector<std::filesystem::path> dirs;
    dirs.push_back(platf::appdata() / "models");
    if (const char *home = std::getenv("HOME"); home && *home) {
      const std::filesystem::path root {home};
      dirs.push_back(root / "Library/Application Support/Sunshine/models");
      dirs.push_back(root / "Library/Application Support/com.colliderli.iina/Models");
      dirs.push_back(root / "Library/Application Support/IINA/Models");
    }
    return dirs;
  }

  /**
   * @brief Package filenames for a depth-model preset, preferred names first.
   *
   * @param model Model preset.
   * @return Filenames, without a directory.
   */
  std::vector<std::string> package_names(stereo::depth_model_e model) {
    if (model == stereo::depth_model_e::depth_anything_3) {
      return {
        "DepthAnything3SmallF16-364x280.mlpackage",
        "DepthAnything3SmallF16-504x504.mlpackage",
        "DepthAnything3SmallF16.mlpackage",
      };
    }
    return {
      "DepthAnythingV2SmallF16-364x280.mlpackage",
      "DepthAnythingV2SmallF16.mlpackage",
      "DepthAnythingV2SmallF16P6.mlpackage",
    };
  }

  /**
   * @brief Locate the Core ML package for the current settings.
   *
   * `SUNSHINE_DEPTH_MODEL` wins and does not fall through when the file is missing.
   *
   * @param settings Active stereoscopic settings.
   * @return Existing package path, or an empty path when none is installed.
   */
  std::filesystem::path locate_model(const stereo::settings_t &settings) {
    namespace fs = std::filesystem;
    if (const char *env = std::getenv("SUNSHINE_DEPTH_MODEL"); env && *env) {
      const fs::path path {env};
      return fs::exists(path) ? path : fs::path {};
    }
    if (settings.depth_model == stereo::depth_model_e::file) {
      const fs::path path {settings.depth_model_path};
      return fs::exists(path) ? path : fs::path {};
    }
    if (settings.depth_model == stereo::depth_model_e::luma) {
      return {};
    }
    const auto names = package_names(settings.depth_model);
    const auto dirs = model_directories();
    for (const auto &name : names) {
      for (const auto &dir : dirs) {
        const fs::path path = dir / name;
        if (fs::exists(path)) {
          return path;
        }
      }
    }
    const std::string prefix = settings.depth_model == stereo::depth_model_e::depth_anything_3 ? "DepthAnything3" : "DepthAnythingV2";
    for (const auto &dir : dirs) {
      std::error_code error;
      if (!fs::is_directory(dir, error)) {
        continue;
      }
      for (const auto &entry : fs::directory_iterator(dir, error)) {
        const auto filename = entry.path().filename().string();
        if (filename.rfind(prefix, 0) == 0 && entry.path().extension() == ".mlpackage") {
          return entry.path();
        }
      }
    }
    return {};
  }

  /**
   * @brief Read a Core ML depth feature into a row-major float map.
   *
   * @param feature Model output feature.
   * @param dest Destination samples. Cleared and filled on success.
   * @param width Output width in samples.
   * @param height Output height in samples.
   * @return True when `dest` holds one sample per pixel.
   */
  bool extract_depth(MLFeatureValue *feature, std::vector<float> &dest, int &width, int &height) {
    if (feature == nil) {
      return false;
    }
    if (MLMultiArray *array = feature.multiArrayValue) {
      const NSArray<NSNumber *> *shape = array.shape;
      const NSArray<NSNumber *> *strides = array.strides;
      if (shape.count < 2 || strides.count != shape.count) {
        return false;
      }
      const int rank = static_cast<int>(shape.count);
      width = shape[rank - 1].intValue;
      height = shape[rank - 2].intValue;
      const int stride_x = strides[rank - 1].intValue;
      const int stride_y = strides[rank - 2].intValue;
      if (width < 1 || height < 1 || stride_x == 0 || stride_y == 0) {
        return false;
      }
      dest.resize(static_cast<std::size_t>(width) * height);
      if (array.dataType == MLMultiArrayDataTypeFloat32) {
        const auto *pointer = static_cast<const float *>(array.dataPointer);
        for (int y = 0; y < height; ++y) {
          for (int x = 0; x < width; ++x) {
            dest[static_cast<std::size_t>(y) * width + x] = pointer[y * stride_y + x * stride_x];
          }
        }
        return true;
      }
      if (array.dataType == MLMultiArrayDataTypeFloat16) {
        const auto *pointer = static_cast<const std::uint16_t *>(array.dataPointer);
        for (int y = 0; y < height; ++y) {
          for (int x = 0; x < width; ++x) {
            dest[static_cast<std::size_t>(y) * width + x] = float_from_half(pointer[y * stride_y + x * stride_x]);
          }
        }
        return true;
      }
    }
    if (CVPixelBufferRef buffer = feature.imageBufferValue) {
      width = static_cast<int>(CVPixelBufferGetWidth(buffer));
      height = static_cast<int>(CVPixelBufferGetHeight(buffer));
      if (width < 1 || height < 1) {
        return false;
      }
      const OSType format = CVPixelBufferGetPixelFormatType(buffer);
      CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
      const auto *base = static_cast<const std::uint8_t *>(CVPixelBufferGetBaseAddress(buffer));
      const int pitch = static_cast<int>(CVPixelBufferGetBytesPerRow(buffer));
      dest.resize(static_cast<std::size_t>(width) * height);
      bool read = false;
      if (base && (format == kCVPixelFormatType_OneComponent32Float || format == kCVPixelFormatType_DepthFloat32 || format == kCVPixelFormatType_DisparityFloat32)) {
        for (int y = 0; y < height; ++y) {
          const auto *row = reinterpret_cast<const float *>(base + static_cast<std::size_t>(y) * pitch);
          std::copy(row, row + width, dest.begin() + static_cast<std::ptrdiff_t>(y) * width);
        }
        read = true;
      } else if (base && (format == kCVPixelFormatType_OneComponent16Half || format == kCVPixelFormatType_DepthFloat16 || format == kCVPixelFormatType_DisparityFloat16)) {
        for (int y = 0; y < height; ++y) {
          const auto *row = reinterpret_cast<const std::uint16_t *>(base + static_cast<std::size_t>(y) * pitch);
          for (int x = 0; x < width; ++x) {
            dest[static_cast<std::size_t>(y) * width + x] = float_from_half(row[x]);
          }
        }
        read = true;
      }
      CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
      return read;
    }
    return false;
  }

  /**
   * @brief Background Core ML depth estimator.
   *
   * One prediction is in flight. Newer frames are dropped until it finishes, and the
   * encode thread keeps warping with the map that is already published.
   */
  class depth_service_t {
  public:
    /**
     * @brief Stop the worker thread.
     */
    ~depth_service_t() {
      {
        std::lock_guard lock {mutex_};
        stop_ = true;
      }
      cv_.notify_all();
      if (thread_.joinable()) {
        thread_.join();
      }
      @autoreleasepool {
        if (model_ != nil) {
          [model_ release];
          model_ = nil;
        }
        if (input_buffer_ != nullptr) {
          CVPixelBufferRelease(input_buffer_);
          input_buffer_ = nullptr;
        }
      }
    }

    /**
     * @brief Copy the newest near-depth map when it has changed.
     *
     * @param dest Destination samples. Replaced when `serial` changes.
     * @param width Map width in samples.
     * @param height Map height in samples.
     * @param serial Last serial the caller has uploaded. Updated on change.
     * @return True when `dest` holds a map, including when it was already current.
     */
    bool copy_latest(std::vector<float> &dest, int &width, int &height, std::uint64_t &serial) {
      std::lock_guard lock {mutex_};
      if (latest_.empty()) {
        return false;
      }
      width = latest_width_;
      height = latest_height_;
      if (serial != latest_serial_) {
        dest = latest_;
        serial = latest_serial_;
      }
      return true;
    }

    /**
     * @brief Queue a BGRA thumbnail when the worker is idle.
     *
     * @param bgra Tightly packed BGRA thumbnail.
     * @param width Thumbnail width in pixels.
     * @param height Thumbnail height in pixels.
     * @param settings Settings naming the model to load.
     */
    void submit(std::vector<std::uint8_t> bgra, int width, int height, const stereo::settings_t &settings) {
      if (settings.mode != stereo::mode_e::convert || settings.depth_model == stereo::depth_model_e::luma || bgra.empty()) {
        return;
      }
      {
        std::lock_guard lock {mutex_};
        if (stop_ || busy_) {
          return;
        }
        busy_ = true;
        job_bgra_ = std::move(bgra);
        job_width_ = width;
        job_height_ = height;
        job_key_ = stereo::depth_model_text(settings);
        job_invert_ = settings.invert_depth;
        if (!started_) {
          started_ = true;
          thread_ = std::thread {[this]() {
            run();
          }};
        }
      }
      cv_.notify_one();
    }

  private:
    /**
     * @brief Load and run predictions until shutdown.
     */
    void run() {
      while (true) {
        std::vector<std::uint8_t> bgra;
        int width = 0;
        int height = 0;
        std::string key;
        bool invert = false;
        {
          std::unique_lock lock {mutex_};
          cv_.wait(lock, [&]() {
            return stop_ || busy_;
          });
          if (stop_) {
            return;
          }
          bgra = std::move(job_bgra_);
          width = job_width_;
          height = job_height_;
          key = job_key_;
          invert = job_invert_;
        }
        @autoreleasepool {
          if (key != loaded_key_) {
            load(key);
          }
          if (model_ != nil) {
            predict(bgra, width, height, invert);
          }
        }
        {
          std::lock_guard lock {mutex_};
          busy_ = false;
        }
      }
    }

    /**
     * @brief Compile and load the package named by `key`.
     *
     * @param key Model name or filesystem path from `stereo::depth_model_text`.
     */
    void load(const std::string &key) {
      loaded_key_ = key;
      if (model_ != nil) {
        [model_ release];
        model_ = nil;
      }
      if (input_name_ != nil) {
        [input_name_ release];
        input_name_ = nil;
      }
      if (output_name_ != nil) {
        [output_name_ release];
        output_name_ = nil;
      }
      if (input_buffer_ != nullptr) {
        CVPixelBufferRelease(input_buffer_);
        input_buffer_ = nullptr;
      }
      stereo::settings_t settings;
      stereo::depth_model_from_view(key, settings);
      const auto path = locate_model(settings);
      if (path.empty()) {
        BOOST_LOG(info) << "No Core ML depth package for ["sv << key << "]. Using luminance depth. Place DepthAnythingV2SmallF16.mlpackage in "sv
                        << (platf::appdata() / "models") << " or set SUNSHINE_DEPTH_MODEL."sv;
        return;
      }
      NSString *path_string = [NSString stringWithUTF8String:path.c_str()];
      NSURL *source = [NSURL fileURLWithPath:path_string];
      NSError *error = nil;
      NSURL *compiled = source;
      if (![[path_string pathExtension] isEqualToString:@"mlmodelc"]) {
        const auto cache_dir = platf::appdata() / "models";
        NSString *cache_directory = [NSString stringWithUTF8String:cache_dir.c_str()];
        NSString *cached_name = [[[path_string lastPathComponent] stringByDeletingPathExtension] stringByAppendingPathExtension:@"mlmodelc"];
        NSString *cached_path = [cache_directory stringByAppendingPathComponent:cached_name];
        NSFileManager *files = [NSFileManager defaultManager];
        NSDate *cached_date = [[files attributesOfItemAtPath:cached_path error:nil] fileModificationDate];
        NSDate *source_date = [[files attributesOfItemAtPath:path_string error:nil] fileModificationDate];
        const bool cache_fresh = cached_date != nil && source_date != nil && [cached_date compare:source_date] != NSOrderedAscending;
        if (cache_fresh) {
          compiled = [NSURL fileURLWithPath:cached_path];
        } else {
          compiled = [MLModel compileModelAtURL:source error:&error];
          if (compiled == nil) {
            BOOST_LOG(warning) << "Could not compile depth model ["sv << path.string() << "]: "sv << (error ? error.localizedDescription.UTF8String : "unknown");
            return;
          }
          [files createDirectoryAtPath:cache_directory withIntermediateDirectories:YES attributes:nil error:nil];
          [files removeItemAtPath:cached_path error:nil];
          if ([files copyItemAtURL:compiled toURL:[NSURL fileURLWithPath:cached_path] error:nil]) {
            compiled = [NSURL fileURLWithPath:cached_path];
          }
        }
      }
      MLModelConfiguration *config = [MLModelConfiguration new];
      config.computeUnits = MLComputeUnitsCPUAndNeuralEngine;
      MLModel *loaded = [MLModel modelWithContentsOfURL:compiled configuration:config error:&error];
      if (loaded == nil) {
        config.computeUnits = MLComputeUnitsAll;
        loaded = [MLModel modelWithContentsOfURL:compiled configuration:config error:&error];
      }
      [config release];
      if (loaded == nil) {
        BOOST_LOG(warning) << "Could not load depth model ["sv << path.string() << "]: "sv << (error ? error.localizedDescription.UTF8String : "unknown");
        return;
      }
      MLModelDescription *description = loaded.modelDescription;
      MLFeatureDescription *input = description.inputDescriptionsByName[@"image"] ?: description.inputDescriptionsByName[@"input"] ?: description.inputDescriptionsByName.allValues.firstObject;
      MLFeatureDescription *output = description.outputDescriptionsByName[@"depth"] ?: description.outputDescriptionsByName[@"output"] ?: description.outputDescriptionsByName.allValues.firstObject;
      MLImageConstraint *constraint = input.imageConstraint;
      if (input == nil || output == nil || constraint == nil) {
        BOOST_LOG(warning) << "Depth model ["sv << path.string() << "] has no image input and depth output"sv;
        return;
      }
      input_width_ = constraint.pixelsWide > 0 ? static_cast<int>(constraint.pixelsWide) : 364;
      input_height_ = constraint.pixelsHigh > 0 ? static_cast<int>(constraint.pixelsHigh) : 280;
      const OSType format = constraint.pixelFormatType == kCVPixelFormatType_32BGRA ? kCVPixelFormatType_32BGRA : kCVPixelFormatType_32ARGB;
      NSDictionary *attrs = @{
        (id) kCVPixelBufferCGImageCompatibilityKey: @YES,
        (id) kCVPixelBufferCGBitmapContextCompatibilityKey: @YES,
        (id) kCVPixelBufferIOSurfacePropertiesKey: @ {},
      };
      if (CVPixelBufferCreate(kCFAllocatorDefault, input_width_, input_height_, format, (__bridge CFDictionaryRef) attrs, &input_buffer_) != kCVReturnSuccess) {
        BOOST_LOG(warning) << "Could not allocate the depth-model input buffer"sv;
        return;
      }
      model_ = [loaded retain];
      input_name_ = [input.name retain];
      output_name_ = [output.name retain];
      filter_.reset();
      BOOST_LOG(info) << "Loaded depth model ["sv << path.filename().string() << "] "sv << input_width_ << 'x' << input_height_ << " on the Neural Engine"sv;
    }

    /**
     * @brief Scale a thumbnail into the model buffer, predict, and publish a smoothed map.
     *
     * @param bgra Tightly packed BGRA thumbnail.
     * @param width Thumbnail width in pixels.
     * @param height Thumbnail height in pixels.
     * @param invert Keep raw model polarity instead of treating larger values as farther.
     */
    void predict(const std::vector<std::uint8_t> &bgra, int width, int height, bool invert) {
      if (model_ == nil || input_buffer_ == nullptr || width < 1 || height < 1) {
        return;
      }
      CVPixelBufferLockBaseAddress(input_buffer_, 0);
      auto *base = static_cast<std::uint8_t *>(CVPixelBufferGetBaseAddress(input_buffer_));
      const int pitch = static_cast<int>(CVPixelBufferGetBytesPerRow(input_buffer_));
      const bool argb = CVPixelBufferGetPixelFormatType(input_buffer_) == kCVPixelFormatType_32ARGB;
      if (base) {
        for (int y = 0; y < input_height_; ++y) {
          const int sy = std::min(y * height / input_height_, height - 1);
          std::uint8_t *row = base + static_cast<std::size_t>(y) * pitch;
          for (int x = 0; x < input_width_; ++x) {
            const int sx = std::min(x * width / input_width_, width - 1);
            const std::uint8_t *pixel = bgra.data() + (static_cast<std::size_t>(sy) * width + sx) * 4;
            std::uint8_t *dst = row + static_cast<std::size_t>(x) * 4;
            if (argb) {
              dst[0] = 255;
              dst[1] = pixel[2];
              dst[2] = pixel[1];
              dst[3] = pixel[0];
            } else {
              dst[0] = pixel[0];
              dst[1] = pixel[1];
              dst[2] = pixel[2];
              dst[3] = 255;
            }
          }
        }
      }
      CVPixelBufferUnlockBaseAddress(input_buffer_, 0);

      NSError *error = nil;
      MLFeatureValue *image = [MLFeatureValue featureValueWithPixelBuffer:input_buffer_];
      MLDictionaryFeatureProvider *provider = [[MLDictionaryFeatureProvider alloc] initWithDictionary:@{input_name_: image} error:&error];
      if (provider == nil) {
        BOOST_LOG(warning) << "Depth model input was rejected: "sv << (error ? error.localizedDescription.UTF8String : "unknown");
        return;
      }
      id<MLFeatureProvider> result = [model_ predictionFromFeatures:provider error:&error];
      [provider release];
      if (result == nil) {
        BOOST_LOG(warning) << "Depth inference failed: "sv << (error ? error.localizedDescription.UTF8String : "unknown");
        return;
      }
      std::vector<float> raw;
      int map_w = 0;
      int map_h = 0;
      if (!extract_depth([result featureValueForName:output_name_], raw, map_w, map_h)) {
        BOOST_LOG(warning) << "Depth model returned no readable depth map"sv;
        return;
      }
      std::vector<float> near(raw.size());
      filter_.ingest_model(raw, near, invert);
      std::lock_guard lock {mutex_};
      latest_ = std::move(near);
      latest_width_ = map_w;
      latest_height_ = map_h;
      ++latest_serial_;
    }

    std::mutex mutex_;  ///< Guards the job slot and the published map.
    std::condition_variable cv_;  ///< Wakes the worker when a thumbnail is queued.
    std::thread thread_;  ///< Prediction thread.
    bool started_ {false};  ///< Whether `thread_` has been started.
    bool stop_ {false};  ///< Requests the worker to exit.
    bool busy_ {false};  ///< A thumbnail is queued or being predicted.
    std::vector<std::uint8_t> job_bgra_;  ///< Thumbnail waiting for the worker.
    int job_width_ {0};  ///< Thumbnail width in pixels.
    int job_height_ {0};  ///< Thumbnail height in pixels.
    std::string job_key_;  ///< Model name for the queued thumbnail.
    bool job_invert_ {false};  ///< Raw-polarity flag for the queued thumbnail.
    std::string loaded_key_;  ///< Model name currently loaded.
    MLModel *model_ {nil};  ///< Loaded Core ML model, retained.
    NSString *input_name_ {nil};  ///< Model image input name, retained.
    NSString *output_name_ {nil};  ///< Model depth output name, retained.
    CVPixelBufferRef input_buffer_ {nullptr};  ///< Model-sized input image.
    int input_width_ {0};  ///< Model input width in pixels.
    int input_height_ {0};  ///< Model input height in pixels.
    stereo::depth_filter_t filter_;  ///< Temporal smoother for model output.
    std::vector<float> latest_;  ///< Published near-depth samples.
    int latest_width_ {0};  ///< Published map width.
    int latest_height_ {0};  ///< Published map height.
    std::uint64_t latest_serial_ {0};  ///< Increments each time `latest_` is replaced.
  };

  /**
   * @brief Shared depth worker for the process.
   *
   * @return The process-wide depth service.
   */
  depth_service_t &depth_service() {
    static depth_service_t service;
    return service;
  }

  /**
   * @brief Downsample a BGRA buffer with a box filter.
   *
   * @param base Source base address.
   * @param src_w Source width in pixels.
   * @param src_h Source height in pixels.
   * @param src_pitch Bytes between source rows.
   * @param dest Tightly packed BGRA thumbnail.
   * @param dst_w Thumbnail width in pixels.
   * @param dst_h Thumbnail height in pixels.
   */
  void box_downsample(const std::uint8_t *base, int src_w, int src_h, int src_pitch, std::vector<std::uint8_t> &dest, int dst_w, int dst_h) {
    dest.resize(static_cast<std::size_t>(dst_w) * dst_h * 4);
    for (int y = 0; y < dst_h; ++y) {
      const int y0 = y * src_h / dst_h;
      const int y1 = std::max((y + 1) * src_h / dst_h, y0 + 1);
      for (int x = 0; x < dst_w; ++x) {
        const int x0 = x * src_w / dst_w;
        const int x1 = std::max((x + 1) * src_w / dst_w, x0 + 1);
        int blue = 0;
        int green = 0;
        int red = 0;
        int count = 0;
        for (int sy = y0; sy < y1; ++sy) {
          for (int sx = x0; sx < x1; ++sx) {
            const std::uint8_t *pixel = base + static_cast<std::size_t>(sy) * src_pitch + static_cast<std::size_t>(sx) * 4;
            blue += pixel[0];
            green += pixel[1];
            red += pixel[2];
            ++count;
          }
        }
        std::uint8_t *out = dest.data() + (static_cast<std::size_t>(y) * dst_w + x) * 4;
        out[0] = static_cast<std::uint8_t>(blue / std::max(count, 1));
        out[1] = static_cast<std::uint8_t>(green / std::max(count, 1));
        out[2] = static_cast<std::uint8_t>(red / std::max(count, 1));
        out[3] = 255;
      }
    }
  }

  /**
   * @brief GPU resources for the stereo kernel.
   */
  struct metal_warp_t {
    id<MTLDevice> device {nil};  ///< System Metal device, retained.
    id<MTLCommandQueue> queue {nil};  ///< Command queue, retained.
    id<MTLComputePipelineState> pipeline {nil};  ///< Compiled stereo kernel, retained.
    CVMetalTextureCacheRef cache {nullptr};  ///< Cache of pixel-buffer textures.
    id<MTLTexture> dummy_depth {nil};  ///< One-pixel depth texture used before a model map exists.
    id<MTLTexture> model_depth {nil};  ///< Latest uploaded model depth, retained.
    int model_width {0};  ///< Width of `model_depth`.
    int model_height {0};  ///< Height of `model_depth`.
    std::uint64_t uploaded_serial {0};  ///< Serial of the map in `model_depth`.
    std::vector<float> depth_samples;  ///< CPU copy of the uploaded map.
    bool unavailable {false};  ///< Metal could not be created. Later frames use the CPU warp.

    /**
     * @brief Release the Metal objects.
     */
    ~metal_warp_t() {
      if (model_depth != nil) {
        [model_depth release];
      }
      if (dummy_depth != nil) {
        [dummy_depth release];
      }
      if (pipeline != nil) {
        [pipeline release];
      }
      if (queue != nil) {
        [queue release];
      }
      if (cache != nullptr) {
        CFRelease(cache);
      }
      if (device != nil) {
        [device release];
      }
    }
  };

  /**
   * @brief Create the stereo pipeline once.
   *
   * @param warp GPU state to initialize.
   * @return True when a kernel can be dispatched.
   */
  bool ensure_metal(metal_warp_t &warp) {
    if (warp.pipeline != nil && warp.queue != nil && warp.cache != nullptr) {
      return true;
    }
    if (warp.unavailable) {
      return false;
    }
    @autoreleasepool {
      id<MTLDevice> device = MTLCreateSystemDefaultDevice();
      if (device == nil) {
        warp.unavailable = true;
        return false;
      }
      NSError *error = nil;
      NSString *source = [[NSString alloc] initWithUTF8String:kStereoShader];
      id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
      [source release];
      if (library == nil) {
        BOOST_LOG(warning) << "Stereo kernel failed to compile: "sv << (error ? error.localizedDescription.UTF8String : "unknown");
        warp.unavailable = true;
        return false;
      }
      id<MTLFunction> function = [library newFunctionWithName:@"stereoPack"];
      id<MTLComputePipelineState> pipeline = [device newComputePipelineStateWithFunction:function error:&error];
      [function release];
      [library release];
      if (pipeline == nil) {
        BOOST_LOG(warning) << "Stereo pipeline failed: "sv << (error ? error.localizedDescription.UTF8String : "unknown");
        warp.unavailable = true;
        return false;
      }
      CVMetalTextureCacheRef cache = nullptr;
      if (CVMetalTextureCacheCreate(kCFAllocatorDefault, nil, device, nil, &cache) != kCVReturnSuccess) {
        [pipeline release];
        warp.unavailable = true;
        return false;
      }
      MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:1 height:1 mipmapped:NO];
      desc.usage = MTLTextureUsageShaderRead;
      desc.storageMode = MTLStorageModeShared;
      id<MTLTexture> dummy = [device newTextureWithDescriptor:desc];
      const float zero = 0.f;
      [dummy replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&zero bytesPerRow:sizeof(float)];
      warp.device = [device retain];
      warp.queue = [device newCommandQueue];
      warp.pipeline = pipeline;
      warp.cache = cache;
      warp.dummy_depth = dummy;
    }
    return warp.pipeline != nil && warp.queue != nil;
  }

  /**
   * @brief Wrap a BGRA pixel buffer as a Metal texture.
   *
   * @param cache Texture cache.
   * @param buffer Pixel buffer. Must be IOSurface-backed BGRA.
   * @param usage How the shader will use the texture.
   * @return Retained texture ref, or null.
   */
  CVMetalTextureRef make_texture(CVMetalTextureCacheRef cache, CVPixelBufferRef buffer, MTLTextureUsage usage) {
    CVMetalTextureRef texture = nullptr;
    (void) usage;
    const auto status = CVMetalTextureCacheCreateTextureFromImage(
      kCFAllocatorDefault,
      cache,
      buffer,
      nil,
      MTLPixelFormatBGRA8Unorm,
      CVPixelBufferGetWidth(buffer),
      CVPixelBufferGetHeight(buffer),
      0,
      &texture
    );
    if (status != kCVReturnSuccess) {
      return nullptr;
    }
    return texture;
  }

  /**
   * @brief Upload a new model map when its serial has changed.
   *
   * @param warp GPU state.
   * @param samples Near-depth samples.
   * @param width Map width.
   * @param height Map height.
   */
  void upload_depth(metal_warp_t &warp, const std::vector<float> &samples, int width, int height) {
    if (width < 1 || height < 1 || samples.size() < static_cast<std::size_t>(width) * height) {
      return;
    }
    if (warp.model_depth == nil || warp.model_width != width || warp.model_height != height) {
      if (warp.model_depth != nil) {
        [warp.model_depth release];
      }
      MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float width:width height:height mipmapped:NO];
      desc.usage = MTLTextureUsageShaderRead;
      desc.storageMode = MTLStorageModeShared;
      warp.model_depth = [warp.device newTextureWithDescriptor:desc];
      warp.model_width = width;
      warp.model_height = height;
    }
    if (warp.model_depth != nil) {
      [warp.model_depth replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0 withBytes:samples.data() bytesPerRow:width * sizeof(float)];
    }
  }

  /**
   * @brief Allocate an IOSurface-backed BGRA buffer.
   *
   * @param width Width in pixels.
   * @param height Height in pixels.
   * @return Retained buffer, or null.
   */
  CVPixelBufferRef make_bgra_buffer(int width, int height) {
    CVPixelBufferRef buffer = nullptr;
    NSDictionary *attrs = @{
      (id) kCVPixelBufferIOSurfacePropertiesKey: @ {},
      (id) kCVPixelBufferMetalCompatibilityKey: @YES,
    };
    if (CVPixelBufferCreate(kCFAllocatorDefault, width, height, kCVPixelFormatType_32BGRA, (__bridge CFDictionaryRef) attrs, &buffer) != kCVReturnSuccess) {
      return nullptr;
    }
    return buffer;
  }

  /**
   * @brief CPU composition into a new BGRA buffer.
   *
   * @param src Source bytes.
   * @param src_w Source width in pixels.
   * @param src_h Source height in pixels.
   * @param src_pitch Bytes between source rows.
   * @param settings Active settings.
   * @param geometry Output packing.
   * @param depth Optional model depth. Null selects luminance.
   * @param depth_w Depth map width.
   * @param depth_h Depth map height.
   * @return Retained buffer, or null.
   */
  CVPixelBufferRef compose_cpu(
    const std::uint8_t *src,
    int src_w,
    int src_h,
    int src_pitch,
    const stereo::settings_t &settings,
    const stereo::geometry_t &geometry,
    const float *depth,
    int depth_w,
    int depth_h
  ) {
    CVPixelBufferRef buffer = make_bgra_buffer(geometry.encode_width, geometry.encode_height);
    if (!buffer) {
      return nullptr;
    }
    CVPixelBufferLockBaseAddress(buffer, 0);
    auto *base = static_cast<std::uint8_t *>(CVPixelBufferGetBaseAddress(buffer));
    const int pitch = static_cast<int>(CVPixelBufferGetBytesPerRow(buffer));
    const bool composed = base && stereo::compose_bgrx(src, src_w, src_h, src_pitch, 4, base, geometry.encode_width, geometry.encode_height, pitch, settings, geometry, depth, depth_w, depth_h, nullptr);
    CVPixelBufferUnlockBaseAddress(buffer, 0);
    if (!composed) {
      CVPixelBufferRelease(buffer);
      return nullptr;
    }
    return buffer;
  }
}  // namespace

namespace platf::macos {
  CVPixelBufferRef compose_stereo_bgra(CVPixelBufferRef src, const stereo::settings_t &settings, int encode_width, int encode_height) {
    if (!src || encode_width < 2 || encode_height < 2 || settings.mode == stereo::mode_e::off) {
      return nullptr;
    }
    @autoreleasepool {
      const int src_w = static_cast<int>(CVPixelBufferGetWidth(src));
      const int src_h = static_cast<int>(CVPixelBufferGetHeight(src));
      const auto geometry = stereo::negotiate(settings, encode_width, encode_height, src_w, src_h);
      const bool bgra = CVPixelBufferGetPixelFormatType(src) == kCVPixelFormatType_32BGRA;

      static metal_warp_t warp;
      static std::mutex warp_mutex;
      std::lock_guard lock {warp_mutex};

      if (bgra && settings.mode == stereo::mode_e::convert && settings.depth_model != stereo::depth_model_e::luma) {
        CVPixelBufferLockBaseAddress(src, kCVPixelBufferLock_ReadOnly);
        const auto *base = static_cast<const std::uint8_t *>(CVPixelBufferGetBaseAddress(src));
        const int pitch = static_cast<int>(CVPixelBufferGetBytesPerRow(src));
        if (base && pitch >= src_w * 4) {
          const int thumb_w = std::clamp(src_w / 3, 160, 640);
          const int thumb_h = std::max(src_h * thumb_w / std::max(src_w, 1), 90);
          std::vector<std::uint8_t> thumb;
          box_downsample(base, src_w, src_h, pitch, thumb, thumb_w, thumb_h);
          depth_service().submit(std::move(thumb), thumb_w, thumb_h, settings);
        }
        CVPixelBufferUnlockBaseAddress(src, kCVPixelBufferLock_ReadOnly);
      }

      int depth_w = 0;
      int depth_h = 0;
      const float *depth_ptr = nullptr;
      if (depth_service().copy_latest(warp.depth_samples, depth_w, depth_h, warp.uploaded_serial)) {
        depth_ptr = warp.depth_samples.data();
      }

      CVPixelBufferRef output = make_bgra_buffer(encode_width, encode_height);
      if (!output) {
        return nullptr;
      }
      const bool metal_ready = bgra && ensure_metal(warp);
      bool drew = false;
      if (metal_ready && warp.cache) {
        if (depth_ptr != nullptr) {
          upload_depth(warp, warp.depth_samples, depth_w, depth_h);
        }
        CVMetalTextureRef src_tex = make_texture(warp.cache, src, MTLTextureUsageShaderRead);
        CVMetalTextureRef dst_tex = make_texture(warp.cache, output, MTLTextureUsageShaderWrite);
        id<MTLTexture> src_mtl = src_tex ? CVMetalTextureGetTexture(src_tex) : nil;
        id<MTLTexture> dst_mtl = dst_tex ? CVMetalTextureGetTexture(dst_tex) : nil;
        id<MTLTexture> depth_mtl = (depth_ptr && warp.model_depth) ? warp.model_depth : warp.dummy_depth;
        if (src_mtl && dst_mtl && depth_mtl) {
          const stereo::warp_t warp_params = stereo::make_warp(settings);
          stereo_uniforms_t uniforms {
            warp_params.max_shift,
            warp_params.convergence,
            warp_params.hole_threshold,
            settings.swap_eyes ? 1.f : 0.f,
            settings.mode == stereo::mode_e::passthrough ? 1.f : 0.f,
            geometry.top_bottom ? 1.f : 0.f,
            static_cast<float>(warp_params.search_pixels),
            depth_ptr != nullptr && settings.mode == stereo::mode_e::convert ? 1.f : 0.f,
          };
          id<MTLCommandBuffer> command = [warp.queue commandBuffer];
          id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
          [encoder setComputePipelineState:warp.pipeline];
          [encoder setTexture:src_mtl atIndex:0];
          [encoder setTexture:depth_mtl atIndex:1];
          [encoder setTexture:dst_mtl atIndex:2];
          [encoder setBytes:&uniforms length:sizeof(uniforms) atIndex:0];
          const NSUInteger thread_w = warp.pipeline.threadExecutionWidth;
          const NSUInteger thread_h = std::max<NSUInteger>(1, warp.pipeline.maxTotalThreadsPerThreadgroup / thread_w);
          [encoder dispatchThreads:MTLSizeMake(encode_width, encode_height, 1) threadsPerThreadgroup:MTLSizeMake(thread_w, thread_h, 1)];
          [encoder endEncoding];
          [command commit];
          [command waitUntilCompleted];
          drew = command.status == MTLCommandBufferStatusCompleted;
        }
        if (src_tex) {
          CFRelease(src_tex);
        }
        if (dst_tex) {
          CFRelease(dst_tex);
        }
        CVMetalTextureCacheFlush(warp.cache, 0);
      }
      if (drew) {
        return output;
      }
      CVPixelBufferRelease(output);

      if (!bgra) {
        BOOST_LOG(error) << "Stereo warp needs a BGRA capture buffer"sv;
        return nullptr;
      }
      CVPixelBufferLockBaseAddress(src, kCVPixelBufferLock_ReadOnly);
      const auto *base = static_cast<const std::uint8_t *>(CVPixelBufferGetBaseAddress(src));
      const int pitch = static_cast<int>(CVPixelBufferGetBytesPerRow(src));
      CVPixelBufferRef cpu = nullptr;
      if (base) {
        cpu = compose_cpu(base, src_w, src_h, pitch, settings, geometry, depth_ptr, depth_w, depth_h);
      }
      CVPixelBufferUnlockBaseAddress(src, kCVPixelBufferLock_ReadOnly);
      return cpu;
    }
  }
}  // namespace platf::macos
