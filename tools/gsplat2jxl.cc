// Copyright (c) the JPEG XL Project Authors. All rights reserved.
//
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#include <jxl/cms.h>
#include <jxl/memory_manager.h>
#include <jxl/types.h>

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "lib/jxl/base/rect.h"
#include "lib/jxl/base/status.h"
#include "lib/jxl/cms/opsin_params.h"
#include "lib/jxl/dots.h"
#include "lib/jxl/enc_aux_out.h"
#include "lib/jxl/enc_bit_writer.h"
#include "lib/jxl/enc_frame.h"
#include "lib/jxl/enc_params.h"
#include "lib/jxl/image_metadata.h"
#include "lib/jxl/image_ops.h"
#include "lib/jxl/memory_manager_internal.h"

namespace jxl {

// Simple RGB to Opsin conversion for splats.
void RGBToOpsin(float r, float g, float b, float opsin[3]) {
  const float* bias = jxl::cms::kOpsinAbsorbanceBias.data();
  const auto& m = jxl::cms::kOpsinAbsorbanceMatrix;

  float l = m[0][0] * r + m[0][1] * g + m[0][2] * b + bias[0];
  float m_val = m[1][0] * r + m[1][1] * g + m[1][2] * b + bias[1];
  float s = m[2][0] * r + m[2][1] * g + m[2][2] * b + bias[2];

  l = std::max(0.0f, l);
  m_val = std::max(0.0f, m_val);
  s = std::max(0.0f, s);

  l = std::cbrt(l) - std::cbrt(bias[0]);
  m_val = std::cbrt(m_val) - std::cbrt(bias[1]);
  s = std::cbrt(s) - std::cbrt(bias[2]);

  opsin[0] = 0.5f * (l - m_val);
  opsin[1] = 0.5f * (l + m_val);
  opsin[2] = s;
}

struct Splat {
  float x, y;
  float sigma_x, sigma_y;
  float angle;
  float r, g, b;
};

std::vector<Splat> ReadSplats(const std::string& filename) {
  std::vector<Splat> splats;
  std::ifstream file(filename);
  if (!file.is_open()) {
    fprintf(stderr, "Failed to open %s\n", filename.c_str());
    return splats;
  }

  std::string line;
  while (std::getline(file, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::stringstream ss(line);
    std::string cell;
    std::vector<float> values;
    while (std::getline(ss, cell, ',')) {
      try {
        values.push_back(std::stof(cell));
      } catch (const std::exception& e) {
        (void)e;
      }
    }
    if (values.size() >= 8) {
      Splat s;
      s.x = values[0];
      s.y = values[1];
      s.sigma_x = values[2];
      s.sigma_y = values[3];
      s.angle = values[4];
      s.r = values[5];
      s.g = values[6];
      s.b = values[7];
      splats.push_back(s);
    }
  }
  return splats;
}

Status Run(const std::string& input_file, const std::string& output_file,
           size_t width, size_t height) {
  JxlMemoryManager mm;
  if (!jxl::MemoryManagerInit(&mm, nullptr)) {
    fprintf(stderr, "MemoryManagerInit failed\n");
    return false;
  }
  JxlMemoryManager* memory_manager = &mm;

  auto splats = jxl::ReadSplats(input_file);
  if (splats.empty()) {
    fprintf(stderr, "No splats read from %s\n", input_file.c_str());
    return false;
  }
  fprintf(stderr, "Read %zu splats\n", splats.size());

  std::vector<jxl::Dot> dot_vec;
  for (const auto& s : splats) {
    jxl::Dot dot;
    dot.x = s.x;
    dot.y = s.y;
    dot.sigma_x = s.sigma_x;
    dot.sigma_y = s.sigma_y;
    dot.angle = s.angle;
    float opsin[3];
    jxl::RGBToOpsin(s.r, s.g, s.b, opsin);
    dot.intensity[0] = opsin[0];
    dot.intensity[1] = opsin[1];
    dot.intensity[2] = opsin[2];
    dot_vec.push_back(dot);
  }
  jxl::DotDictionary dots;
  dots.SetDots(std::move(dot_vec));

  jxl::CodecMetadata metadata;
  if (!metadata.size.Set(width, height)) {
    fprintf(stderr, "Failed to set image size\n");
    return false;
  }
  metadata.m.xyb_encoded = true;

  fprintf(stderr, "Creating opsin image %zu x %zu\n", width, height);
  jxl::Image3F opsin;
  JXL_ASSIGN_OR_RETURN(opsin,
                       jxl::Image3F::Create(memory_manager, width, height));
  jxl::ZeroFillImage(&opsin);

  if (!dots.InitializeDrawCache(width, height)) {
    fprintf(stderr, "Failed to initialize dots draw cache\n");
    return false;
  }
  dots.AddTo(&opsin, jxl::Rect(0, 0, width, height));

  jxl::CompressParams cparams;
  cparams.custom_dots = dots;
  cparams.speed_tier = jxl::SpeedTier::kSquirrel;

  jxl::BitWriter writer(memory_manager);
  jxl::AuxOut aux_out;

  Status header_status =
      writer.WithMaxBits(1024, jxl::LayerType::Header, &aux_out, [&] {
        // Signature
        writer.Write(16, 0x0AFF);
        if (!jxl::Bundle::Write(metadata.size, &writer, jxl::LayerType::Header,
                                &aux_out))
          return false;
        if (!jxl::WriteImageMetadata(metadata.m, &writer,
                                     jxl::LayerType::Header, &aux_out))
          return false;
        if (!jxl::Bundle::Write(metadata.transform_data, &writer,
                                jxl::LayerType::Header, &aux_out))
          return false;
        return true;
      });
  if (!header_status) {
    fprintf(stderr, "Failed to write headers\n");
    return false;
  }

  jxl::ImageBundle ib(memory_manager, &metadata.m);
  if (!ib.SetFromImage(std::move(opsin), jxl::ColorEncoding::SRGB())) {
    fprintf(stderr, "Failed to set image bundle from opsin\n");
    return false;
  }

  jxl::FrameInfo frame_info;
  frame_info.is_last = true;
  frame_info.ib_needs_color_transform = false;

  const JxlCmsInterface* cms = JxlGetDefaultCms();
  if (!cms) {
    fprintf(stderr, "JxlGetDefaultCms returned null\n");
    return false;
  }

  fprintf(stderr, "Encoding frame\n");
  writer.ZeroPadToByte();
  if (!jxl::EncodeFrame(memory_manager, cparams, frame_info, &metadata, ib,
                        *cms, nullptr, &writer, &aux_out)) {
    fprintf(stderr, "EncodeFrame failed\n");
    return false;
  }

  writer.ZeroPadToByte();

  fprintf(stderr, "Writing to file %s\n", output_file.c_str());
  std::ofstream out(output_file, std::ios::binary);
  if (!out.is_open()) {
    fprintf(stderr, "Failed to open output file %s\n", output_file.c_str());
    return false;
  }
  out.write(reinterpret_cast<const char*>(writer.GetSpan().data()),
            writer.GetSpan().size());

  fprintf(stderr, "Encoded %zu splats to %s\n", splats.size(),
          output_file.c_str());

  return true;
}

}  // namespace jxl

int main(int argc, char** argv) {
  if (argc < 4) {
    fprintf(stderr, "Usage: %s input.csv output.jxl width height\n", argv[0]);
    return 1;
  }

  std::string input_file = argv[1];
  std::string output_file = argv[2];
  size_t width = std::stoul(argv[3]);
  size_t height = std::stoul(argv[4]);

  if (!jxl::Run(input_file, output_file, width, height)) {
    return 1;
  }

  return 0;
}
