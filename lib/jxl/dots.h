// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#ifndef LIB_JXL_DOTS_H_
#define LIB_JXL_DOTS_H_

#include <jxl/memory_manager.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "lib/jxl/base/rect.h"
#include "lib/jxl/base/status.h"
#include "lib/jxl/image.h"

namespace jxl {

// Quantization constants for Ellipse dots
static const size_t kEllipsePosQ = 2;  // Quantization level for the position
static const double kEllipseMinSigma = 0.1;  // Minimum sigma value
static const double kEllipseMaxSigma = 3.1;  // Maximum Sigma value
static const size_t kEllipseSigmaQ =
    16;  // Number of quantization levels for sigma
static const size_t kEllipseAngleQ = 8;  // Quantization level for the angle
// TODO(user): fix these values.
static const std::array<double, 3> kEllipseMinIntensity{{-0.05, 0.0, -0.5}};
static const std::array<double, 3> kEllipseMaxIntensity{{0.05, 1.0, 0.4}};
static const std::array<size_t, 3> kEllipseIntensityQ{{10, 36, 10}};

class BitReader;

enum DotContexts : size_t {
  kNumDotsContext = 0,
  kDotPosContext,
  kDotSigmaContext,
  kDotAngleContext,
  kDotIntensityContext,
  kNumDotContexts
};

struct Dot {
  double x;
  double y;
  double sigma_x;
  double sigma_y;
  double angle;
  std::array<double, 3> intensity;
};

class DotDictionary {
 public:
  DotDictionary() = default;

  bool HasAny() const { return !dots_.empty(); }

  void Clear() { dots_.clear(); }

  Status Decode(JxlMemoryManager* memory_manager, BitReader* br);

  Status InitializeDrawCache(size_t image_xsize, size_t image_ysize);

  void AddTo(Image3F* opsin, const Rect& opsin_rect) const;
  void SubtractFrom(Image3F* opsin) const;

  void ApplyToRow(float* JXL_RESTRICT row_x, float* JXL_RESTRICT row_y,
                  float* JXL_RESTRICT row_b, size_t y, size_t x0, size_t x1,
                  float multiplier) const;

  const std::vector<Dot>& GetDots() const { return dots_; }
  void SetDots(std::vector<Dot> dots) { dots_ = std::move(dots); }

 private:
  std::vector<Dot> dots_;
  std::vector<size_t> row_dot_indices_;
  std::vector<size_t> row_start_;
};

}  // namespace jxl

#endif  // LIB_JXL_DOTS_H_
