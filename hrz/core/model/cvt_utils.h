// SPDX-FileCopyrightText: Copyright 2021 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "hrz/core/jobs/decompress_draco_mesh.h"
#include "hrz/core/model/ubo_defs.h"

#include <mycelium/backend.h>
#include <mycelium/properties.h>

namespace hrz::model
{

[[maybe_unused]]
static my::VertexFormat _convert_vertex_format_type(
    hrz_jobs::DecompressedDracoMesh::Attribute::DataType data_type)
{
    switch (data_type)
    {
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::INT8:
            return my::VertexFormat::Int8;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::UINT8:
            return my::VertexFormat::UInt8;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::INT16:
            return my::VertexFormat::Int16;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::UINT16:
            return my::VertexFormat::UInt16;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::INT32:
            return my::VertexFormat::Int32;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::UINT32:
            return my::VertexFormat::UInt32;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::FLOAT16:
            return my::VertexFormat::Float16;
        case hrz_jobs::DecompressedDracoMesh::Attribute::DataType::FLOAT32:
            return my::VertexFormat::Float32;
        default: assert(false && "Unhandled case"); return my::VertexFormat::UInt8;
    }
}

[[maybe_unused]]
static my::VertexFormat _convert_vertex_format(
    const hrz_jobs::DecompressedDracoMesh::Attribute& attr)
{
    auto format =
        my::to_vector_size(_convert_vertex_format_type(attr.data_type), attr.component_count);

    if (attr.normalized
        && attr.compression == hrz_jobs::DecompressedDracoMesh::Attribute::Compression::NONE)
    {
        format = my::to_normalized(format);
    }
    else if (
        attr.compression == hrz_jobs::DecompressedDracoMesh::Attribute::Compression::OCT_ENCODED
        || attr.compression == hrz_jobs::DecompressedDracoMesh::Attribute::Compression::QUANTIZED)
    {
        // Those are integer attributes normally but we only have floating point
        // attributes so we mark them as scaled to avoid normalization and to be
        // able to bind them to a floating point vertex input stream.
        format = my::to_scaled(format);
    }

    return format;
}

inline my::IndexType _convert_index_type(hrz_jobs::DecompressedDracoMesh::IndexType index_type)
{
    switch (index_type)
    {
        using enum hrz_jobs::DecompressedDracoMesh::IndexType;
        case UBYTE: return my::IndexType::UByte;
        case USHORT: return my::IndexType::UShort;
        case UINT: return my::IndexType::UInt;
        default: assert(false && "Unhandled case"); return my::IndexType::UShort;
    }
}

inline VertexCompressionType _convert_compression_type(
    hrz_jobs::DecompressedDracoMesh::Attribute::Compression compression)
{
    switch (compression)
    {
        using enum hrz_jobs::DecompressedDracoMesh::Attribute::Compression;
        case NONE: return VertexCompressionType::None;
        case QUANTIZED: return VertexCompressionType::Quantized;
        case OCT_ENCODED: return VertexCompressionType::Octahedral;
        default: assert(false && "Unhanded case"); return VertexCompressionType::None;
    }
}

[[maybe_unused]]
static VertexCompressionParamsUniformData _to_compression_uniform_data(
    const hrz_jobs::DecompressedDracoMesh::Attribute& attr)
{
    using Type = VertexCompressionType;

    const Type type = _convert_compression_type(attr.compression);

    VertexCompressionParamsUniformData uniform_data;
    uniform_data.type = type;

    if (type == Type::None)
    {
        uniform_data = VertexCompressionParamsUniformData::none();
    }
    else if (type == Type::Quantized)
    {
        lm::vec3 offset{};
        for (size_t i = 0; i < attr.quantization_mins.size() && i < 3; ++i)
        {
            offset.m[i] = attr.quantization_mins.at(i);
        }

        const float scale = attr.quantization_range / (float)((1 << attr.quantization_bits) - 1);

        uniform_data = VertexCompressionParamsUniformData::quantized(offset, lm::vec3(scale));
    }
    else if (type == Type::Octahedral)
    {
        // Once decoded, the values always go from -1 to 1, so the range
        // is always 2. Shifting values from [0,2] to [-1,1] is done in
        // the vertex shader.
        // For oct-encoded values, the maximum value is 1 less than the
        // maximum encodable value, hence `-2`. This is likely to allow
        // encoding 0.
        // See normal_compression_utils.h in the Draco sources.
        const float scale = 2.0F / (float)((1 << attr.quantization_bits) - 2);

        uniform_data = VertexCompressionParamsUniformData::octahedral(lm::vec3(scale));
    }
    else
    {
        assert(false && "Unhandled case");
    }
    return uniform_data;
}

} // namespace hrz::model
