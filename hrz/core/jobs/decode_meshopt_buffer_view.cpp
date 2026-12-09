// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/core/jobs/decode_meshopt_buffer_view.h"

#include "hrz/common/profiling.h"
#include "hrz/core/jobs/jobs_declarations.h"
#include "hrz/fnd/log.h"

#include <meshoptimizer.h>

namespace hrz_jobs
{

bool decode_meshopt_data(
    const hrz::MeshoptBufferViewInfo& info,
    std::span<const std::byte> source_buffer,
    std::span<std::byte> output)
{
    if (info.byte_length > source_buffer.size()
        || info.byte_offset > source_buffer.size() - info.byte_length)
    {
        HRZ_LOG_ERROR(
            "Meshopt buffer view byte offset and length exceed blob size: {} + {} > {}",
            info.byte_offset, info.byte_length, source_buffer.size());
        return false;
    }

    if (info.byte_stride == 0 || output.size() / info.byte_stride != info.count
        || output.size() % info.byte_stride != 0)
    {
        HRZ_LOG_ERROR(
            "Meshopt output size {} does not match count {} * byte stride {}", output.size(),
            info.count, info.byte_stride);
        return false;
    }

    const auto input = source_buffer.subspan(info.byte_offset, info.byte_length);
    const auto* input_data = (const unsigned char*)input.data();

    switch (info.mode)
    {
        case hrz::MeshoptMode::Attributes:
        {
            const auto result = meshopt_decodeVertexBuffer(
                output.data(), info.count, info.byte_stride, input_data, input.size());
            if (result != 0)
            {
                HRZ_LOG_ERROR("Failed to decode meshopt vertex buffer, error code: {}", result);
                return false;
            }
            break;
        }
        case hrz::MeshoptMode::Triangles:
        {
            const auto result = meshopt_decodeIndexBuffer(
                output.data(), info.count, info.byte_stride, input_data, input.size());
            if (result != 0)
            {
                HRZ_LOG_ERROR("Failed to decode meshopt index buffer, error code: {}", result);
                return false;
            }
            break;
        }
        case hrz::MeshoptMode::Indices:
        {
            const auto result = meshopt_decodeIndexSequence(
                output.data(), info.count, info.byte_stride, input_data, input.size());
            if (result != 0)
            {
                HRZ_LOG_ERROR("Failed to decode meshopt index sequence, error code: {}", result);
                return false;
            }
            break;
        }
        default: HRZ_LOG_ERROR("Unsupported meshopt mode: {}", (int)info.mode); return false;
    }

    switch (info.filter)
    {
        case hrz::MeshoptFilter::None: break;
        case hrz::MeshoptFilter::Octahedral:
            meshopt_decodeFilterOct(output.data(), info.count, info.byte_stride);
            break;
        case hrz::MeshoptFilter::Quaternion:
            meshopt_decodeFilterQuat(output.data(), info.count, info.byte_stride);
            break;
        case hrz::MeshoptFilter::Exponential:
            meshopt_decodeFilterExp(output.data(), info.count, info.byte_stride);
            break;
        case hrz::MeshoptFilter::Color:
            meshopt_decodeFilterColor(output.data(), info.count, info.byte_stride);
            break;
        default: HRZ_LOG_ERROR("Unsupported meshopt filter: {}", (int)info.filter); return false;
    }

    return true;
}

} // namespace hrz_jobs

namespace hrz_jobs::decode_meshopt_buffer_view
{

hrz_jobs::JobResult run(
    const hrz_jobs::DecodeMeshoptBufferViewParams& params,
    hrz::blobs::BlobHandle& response,
    const JobContext& context)
{
    HRZ_SCOPED_SAMPLE("decode meshopt buffer view");

    const auto& info = params.meshopt_info;

    auto output_blob_opt =
        hrz::blobs::allocate_blob_sync(context.get_blob_allocator(), info.count * info.byte_stride);
    if (!output_blob_opt.has_value())
    {
        HRZ_LOG_ERROR("Failed to allocate output blob for meshopt buffer view decoding");
        return hrz_jobs::JobResult::FAILURE;
    }

    {
        const auto input_data = params.blob.get_data();
        auto output_data = output_blob_opt->get_mutable_data();

        if (!hrz_jobs::decode_meshopt_data(
                info, input_data.as_bytes(), output_data.as_writable_bytes()))
        {
            return hrz_jobs::JobResult::FAILURE;
        }
    }

    response = std::move(*output_blob_opt);
    return hrz_jobs::JobResult::SUCCESS;
}

} // namespace hrz_jobs::decode_meshopt_buffer_view
