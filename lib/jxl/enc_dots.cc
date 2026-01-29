// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include "lib/jxl/enc_dots.h"

#include <cmath>
#include <vector>

#include "lib/jxl/base/rect.h"
#include "lib/jxl/base/status.h"
#include "lib/jxl/dots.h"
#include "lib/jxl/enc_ans.h"
#include "lib/jxl/enc_bit_writer.h"
#include "lib/jxl/pack_signed.h"

namespace jxl {

namespace {

uint32_t Quantize(double val, uint32_t q, double minval, double maxval) {
  if (q <= 1) return 0;
  double v = (val - minval) * (q - 1) / (maxval - minval);
  return static_cast<uint32_t>(
      std::max(0.0, std::min(static_cast<double>(q - 1), std::round(v))));
}
}  // namespace

Status EncodeDots(const DotDictionary& dots, BitWriter* writer, LayerType layer,
                  const HistogramParams& histogram_params, AuxOut* aux_out) {
  std::vector<std::vector<Token>> tokens(1);
  const std::vector<Dot>& dot_list = dots.GetDots();
  tokens[0].emplace_back(kNumDotsContext,
                         static_cast<uint32_t>(dot_list.size()));

  int64_t last_x = 0;
  int64_t last_y = 0;

  for (size_t i = 0; i < dot_list.size(); i++) {
    const auto& dot = dot_list[i];
    int64_t x = std::lround(dot.x);
    int64_t y = std::lround(dot.y);

    if (i == 0) {
      tokens[0].emplace_back(kDotPosContext, static_cast<uint32_t>(x));
      tokens[0].emplace_back(kDotPosContext, static_cast<uint32_t>(y));
    } else {
      tokens[0].emplace_back(kDotPosContext, PackSigned(x - last_x));
      tokens[0].emplace_back(kDotPosContext, PackSigned(y - last_y));
    }
    last_x = x;
    last_y = y;

    tokens[0].emplace_back(kDotSigmaContext,
                           Quantize(dot.sigma_x, kEllipseSigmaQ,
                                    kEllipseMinSigma, kEllipseMaxSigma));
    tokens[0].emplace_back(kDotSigmaContext,
                           Quantize(dot.sigma_y, kEllipseSigmaQ,
                                    kEllipseMinSigma, kEllipseMaxSigma));
    tokens[0].emplace_back(kDotAngleContext,
                           Quantize(dot.angle, kEllipseAngleQ, -M_PI, M_PI));
    for (size_t c = 0; c < 3; c++) {
      tokens[0].emplace_back(
          kDotIntensityContext,
          Quantize(dot.intensity[c], kEllipseIntensityQ[c],
                   kEllipseMinIntensity[c], kEllipseMaxIntensity[c]));
    }
  }

  EntropyEncodingData codes;
  JXL_ASSIGN_OR_RETURN(
      size_t cost,
      BuildAndEncodeHistograms(writer->memory_manager(), histogram_params,
                               kNumDotContexts, tokens, &codes, writer, layer,
                               aux_out));
  (void)cost;
  JXL_RETURN_IF_ERROR(WriteTokens(tokens[0], codes, 0, writer, layer, aux_out));
  return true;
}

}  // namespace jxl
