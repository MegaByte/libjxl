// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include "lib/jxl/dots.h"

#include <jxl/memory_manager.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "lib/jxl/base/rect.h"
#include "lib/jxl/base/status.h"
#include "lib/jxl/dec_ans.h"
#include "lib/jxl/dec_bit_reader.h"
#include "lib/jxl/pack_signed.h"

namespace jxl {

namespace {

double Dequantize(uint32_t val, uint32_t q, double minval, double maxval) {
  if (q <= 1) return minval;
  return minval + val * (maxval - minval) / (q - 1);
}

double DotGaussianModel(double dx, double dy, double ct, double st,
                        double sigma_x, double sigma_y, double intensity) {
  double rx = ct * dx + st * dy;
  double ry = -st * dx + ct * dy;
  double md = (rx * rx / sigma_x) + (ry * ry / sigma_y);
  return intensity * std::exp(-0.5 * md);
}
}  // namespace

Status DotDictionary::Decode(JxlMemoryManager* memory_manager, BitReader* br) {
  std::vector<uint8_t> context_map;
  ANSCode code;
  JXL_RETURN_IF_ERROR(DecodeHistograms(memory_manager, br, kNumDotContexts,
                                       &code, &context_map));
  JXL_ASSIGN_OR_RETURN(ANSSymbolReader decoder,
                       ANSSymbolReader::Create(&code, br));

  auto read_num = [&](size_t context) -> size_t {
    return decoder.ReadHybridUint(context, br, context_map);
  };

  size_t num_dots = read_num(kNumDotsContext);
  dots_.clear();
  dots_.reserve(num_dots);

  int64_t last_x = 0;
  int64_t last_y = 0;

  for (size_t i = 0; i < num_dots; i++) {
    Dot dot;
    if (i == 0) {
      dot.x = read_num(kDotPosContext);
      dot.y = read_num(kDotPosContext);
    } else {
      dot.x = last_x + UnpackSigned(read_num(kDotPosContext));
      dot.y = last_y + UnpackSigned(read_num(kDotPosContext));
    }
    last_x = static_cast<int64_t>(dot.x);
    last_y = static_cast<int64_t>(dot.y);

    dot.sigma_x = Dequantize(read_num(kDotSigmaContext), kEllipseSigmaQ,
                             kEllipseMinSigma, kEllipseMaxSigma);
    dot.sigma_y = Dequantize(read_num(kDotSigmaContext), kEllipseSigmaQ,
                             kEllipseMinSigma, kEllipseMaxSigma);
    dot.angle =
        Dequantize(read_num(kDotAngleContext), kEllipseAngleQ, -M_PI, M_PI);
    for (size_t c = 0; c < 3; c++) {
      dot.intensity[c] =
          Dequantize(read_num(kDotIntensityContext), kEllipseIntensityQ[c],
                     kEllipseMinIntensity[c], kEllipseMaxIntensity[c]);
    }
    dots_.push_back(dot);
  }

  if (!decoder.CheckANSFinalState()) {
    return JXL_FAILURE("ANS checksum failure.");
  }
  return true;
}

Status DotDictionary::InitializeDrawCache(size_t image_xsize,
                                          size_t image_ysize) {
  row_dot_indices_.clear();
  row_start_.clear();
  std::vector<std::pair<size_t, size_t>> dots_by_y;

  for (size_t i = 0; i < dots_.size(); i++) {
    const auto& dot = dots_[i];
    double maximum_distance = 3.0 * std::max(dot.sigma_x, dot.sigma_y);

    int y0 =
        std::max(0, static_cast<int>(std::round(dot.y - maximum_distance)));
    int y1 =
        std::min(static_cast<int>(image_ysize),
                 static_cast<int>(std::round(dot.y + maximum_distance)) + 1);
    for (int y = y0; y < y1; y++) {
      dots_by_y.emplace_back(y, i);
    }
  }

  std::sort(dots_by_y.begin(), dots_by_y.end());
  row_dot_indices_.resize(dots_by_y.size());
  row_start_.resize(image_ysize + 1, 0);
  for (size_t i = 0; i < dots_by_y.size(); i++) {
    row_dot_indices_[i] = dots_by_y[i].second;
    size_t y = dots_by_y[i].first;
    if (y < image_ysize) {
      row_start_[y + 1]++;
    }
  }
  for (size_t y = 0; y < image_ysize; y++) {
    row_start_[y + 1] += row_start_[y];
  }
  return true;
}

void DotDictionary::AddTo(Image3F* opsin, const Rect& opsin_rect) const {
  for (size_t y = 0; y < opsin_rect.ysize(); y++) {
    size_t abs_y = opsin_rect.y0() + y;
    float* JXL_RESTRICT row_x = opsin->PlaneRow(0, abs_y) + opsin_rect.x0();
    float* JXL_RESTRICT row_y = opsin->PlaneRow(1, abs_y) + opsin_rect.x0();
    float* JXL_RESTRICT row_z = opsin->PlaneRow(2, abs_y) + opsin_rect.x0();
    ApplyToRow(row_x, row_y, row_z, abs_y, opsin_rect.x0(), opsin_rect.x1(),
               1.0f);
  }
}

void DotDictionary::SubtractFrom(Image3F* opsin) const {
  for (size_t y = 0; y < opsin->ysize(); y++) {
    float* JXL_RESTRICT row_x = opsin->PlaneRow(0, y);
    float* JXL_RESTRICT row_y = opsin->PlaneRow(1, y);
    float* JXL_RESTRICT row_z = opsin->PlaneRow(2, y);
    ApplyToRow(row_x, row_y, row_z, y, 0, opsin->xsize(), -1.0f);
  }
}

void DotDictionary::ApplyToRow(float* JXL_RESTRICT row_x,
                               float* JXL_RESTRICT row_y,
                               float* JXL_RESTRICT row_b, size_t y, size_t x0,
                               size_t x1, float multiplier) const {
  if (dots_.empty()) return;
  if (y >= row_start_.size() - 1) {
    return;
  }
  float* rows[3] = {row_x, row_y, row_b};
  for (size_t i = row_start_[y]; i < row_start_[y + 1]; i++) {
    const auto& dot = dots_[row_dot_indices_[i]];
    double maximum_distance = 3.0 * std::max(dot.sigma_x, dot.sigma_y);
    double ct = std::cos(dot.angle);
    double st = std::sin(dot.angle);
    int r = static_cast<int>(maximum_distance) + 1;
    int ix0 = std::max(static_cast<int>(x0), static_cast<int>(dot.x) - r);
    int ix1 = std::min(static_cast<int>(x1), static_cast<int>(dot.x) + r + 1);

    for (int x = ix0; x < ix1; x++) {
      double dx = x - dot.x;
      double dy = y - dot.y;
      double rx = ct * dx + st * dy;
      double ry = -st * dx + ct * dy;
      double md = (rx * rx / dot.sigma_x) + (ry * ry / dot.sigma_y);
      double factor = std::exp(-0.5 * md);
      for (int c = 0; c < 3; c++) {
        rows[c][x - x0] +=
            static_cast<float>(multiplier * dot.intensity[c] * factor);
      }
    }
  }
}

}  // namespace jxl
