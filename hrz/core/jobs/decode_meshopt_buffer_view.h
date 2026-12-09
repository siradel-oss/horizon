// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "hrz/common/blob_allocator.h"
#include "hrz/common/meshopt.h"

#include <cstddef>
#include <span>

namespace hrz_jobs
{

struct DecodeMeshoptBufferViewParams
{
    hrz::MeshoptBufferViewInfo meshopt_info;
    hrz::blobs::BlobHandle blob;
};

/**
 * Decodes a meshopt-compressed buffer view. `source_buffer` is the whole buffer the
 * compressed data lives in. `output` must be exactly `count * byte_stride` bytes.
 * This does the same thing as the job, but synchronously. Can be useful for small data.
 */
[[nodiscard]] bool decode_meshopt_data(
    const hrz::MeshoptBufferViewInfo& info,
    std::span<const std::byte> source_buffer,
    std::span<std::byte> output);

} // namespace hrz_jobs
