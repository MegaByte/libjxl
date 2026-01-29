// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#ifndef LIB_JXL_ENC_DOTS_H_
#define LIB_JXL_ENC_DOTS_H_

#include "lib/jxl/base/rect.h"
#include "lib/jxl/base/status.h"
#include "lib/jxl/dots.h"
#include "lib/jxl/enc_ans.h"
#include "lib/jxl/enc_bit_writer.h"

namespace jxl {

struct AuxOut;
enum class LayerType : uint8_t;

Status EncodeDots(const DotDictionary& dots, BitWriter* writer, LayerType layer,
                  const HistogramParams& histogram_params, AuxOut* aux_out);

}  // namespace jxl

#endif  // LIB_JXL_ENC_DOTS_H_
