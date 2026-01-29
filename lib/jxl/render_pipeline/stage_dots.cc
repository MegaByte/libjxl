// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include "lib/jxl/render_pipeline/stage_dots.h"

#include <cstddef>
#include <memory>

#include "lib/jxl/base/common.h"
#include "lib/jxl/base/status.h"
#include "lib/jxl/dots.h"
#include "lib/jxl/render_pipeline/render_pipeline_stage.h"

namespace jxl {
namespace {
class DotsStage : public RenderPipelineStage {
 public:
  explicit DotsStage(const DotDictionary* dots)
      : RenderPipelineStage(RenderPipelineStage::Settings()), dots_(*dots) {}

  Status ProcessRow(const RowInfo& input_rows, const RowInfo& output_rows,
                    size_t xextra, size_t xsize, size_t xpos, size_t ypos,
                    size_t thread_id) const final {
    float* row_x = GetInputRow(input_rows, 0, 0);
    float* row_y = GetInputRow(input_rows, 1, 0);
    float* row_b = GetInputRow(input_rows, 2, 0);
    dots_.ApplyToRow(row_x, row_y, row_b, ypos, xpos, xpos + xsize, 1.0f);
    return true;
  }

  RenderPipelineChannelMode GetChannelMode(size_t c) const final {
    return c < 3 ? RenderPipelineChannelMode::kInPlace
                 : RenderPipelineChannelMode::kIgnored;
  }

  const char* GetName() const override { return "Dots"; }

 private:
  const DotDictionary& dots_;
};
}  // namespace

std::unique_ptr<RenderPipelineStage> GetDotsStage(const DotDictionary* dots) {
  return jxl::make_unique<DotsStage>(dots);
}

}  // namespace jxl
