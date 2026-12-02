// SPDX-FileCopyrightText: Copyright 2020 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/core/jobs/decompress_draco_mesh.h"

#include "hrz/common/profiling.h"
#include "hrz/core/jobs/jobs_declarations.h"
#include "hrz/fnd/function_ref.h"
#include "hrz/fnd/log.h"
#include "hrz/fnd/maths.h"
#include "hrz/fnd/meta.h"

#include <draco/attributes/attribute_octahedron_transform.h>
#include <draco/attributes/attribute_quantization_transform.h>
#include <draco/compression/decode.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

using Mesh = hrz_jobs::DecompressedDracoMesh;

namespace
{

Mesh::Attribute::Type convert_vertex_type(draco::GeometryAttribute::Type type)
{
    switch (type)
    {
        case draco::GeometryAttribute::Type::POSITION:
            return Mesh::Attribute::Type::POSITION_ATTRIBUTE;
        case draco::GeometryAttribute::Type::NORMAL: return Mesh::Attribute::Type::NORMAL_ATTRIBUTE;
        case draco::GeometryAttribute::Type::COLOR: return Mesh::Attribute::Type::COLOR_ATTRIBUTE;
        case draco::GeometryAttribute::Type::TEX_COORD:
            return Mesh::Attribute::Type::TEXCOORD_ATTRIBUTE;
        case draco::GeometryAttribute::Type::GENERIC:
            return Mesh::Attribute::Type::GENERIC_ATTRIBUTE;
        default: assert(false && "Unhandled case"); return Mesh::Attribute::Type::GENERIC_ATTRIBUTE;
    }
}

Mesh::Attribute::DataType convert_vertex_data_type(draco::DataType data_type)
{
    switch (data_type)
    {
        case draco::DataType::DT_INT8: return Mesh::Attribute::DataType::INT8;
        case draco::DataType::DT_UINT8: return Mesh::Attribute::DataType::UINT8;
        case draco::DataType::DT_INT16: return Mesh::Attribute::DataType::INT16;
        case draco::DataType::DT_UINT16: return Mesh::Attribute::DataType::UINT16;
        case draco::DataType::DT_INT32:
        case draco::DataType::DT_INT64: return Mesh::Attribute::DataType::INT32;
        case draco::DataType::DT_UINT32:
        case draco::DataType::DT_UINT64: return Mesh::Attribute::DataType::UINT32;
        case draco::DataType::DT_FLOAT32:
        case draco::DataType::DT_FLOAT64: return Mesh::Attribute::DataType::FLOAT32;
        case draco::DataType::DT_BOOL: return Mesh::Attribute::DataType::INT8;
        default:
            HRZ_LOG_WARNING("Unsupported Draco vertex format: {}", fmt::underlying(data_type));
            return Mesh::Attribute::DataType::UINT8;
    }
}

/**
 * Return size in bytes.
 */
size_t get_vertex_data_type_size(Mesh::Attribute::DataType type)
{
    switch (type)
    {
        case Mesh::Attribute::DataType::INT8:
        case Mesh::Attribute::DataType::UINT8: return 1;
        case Mesh::Attribute::DataType::INT16:
        case Mesh::Attribute::DataType::UINT16: return 2;
        case Mesh::Attribute::DataType::INT32:
        case Mesh::Attribute::DataType::UINT32: return 4;
        case Mesh::Attribute::DataType::FLOAT16: return 2;
        case Mesh::Attribute::DataType::FLOAT32: return 4;
        default: assert(false && "Unhandled case"); return 0;
    }
}

Mesh::Attribute::DataType get_vertex_data_type_for_quantization_bits(uint32_t bits)
{
    if (bits <= 8)
    {
        return Mesh::Attribute::DataType::UINT8;
    }
    else if (bits <= 16)
    {
        return Mesh::Attribute::DataType::UINT16;
    }
    else
    {
        return Mesh::Attribute::DataType::UINT32;
    }
}

struct Attribute
{
    const draco::PointAttribute* draco;
    Mesh::Attribute::Compression compression;
    uint32_t quantization_bits = 0;
    std::array<float, 4> quantization_min_values = {0, 0, 0, 0};
    float quantization_range = 0;
    size_t size = 0;
    size_t offset = 0;
};

Mesh::Attribute::DataType get_vertex_data_type_for_attribute(const Attribute& attribute)
{
    if (attribute.compression == Mesh::Attribute::Compression::NONE)
    {
        return convert_vertex_data_type(attribute.draco->data_type());
    }
    else
    {
        return get_vertex_data_type_for_quantization_bits(attribute.quantization_bits);
    }
}

Attribute get_mesh_attribute(const draco::Mesh* mesh, int index)
{
    Attribute attribute;
    attribute.draco = mesh->attribute(index);

    draco::AttributeQuantizationTransform quantization;
    draco::AttributeOctahedronTransform octahedron;

    if (quantization.InitFromAttribute(*attribute.draco))
    {
        attribute.compression = Mesh::Attribute::Compression::QUANTIZED;
        attribute.quantization_bits = quantization.quantization_bits();
        for (unsigned int i = 0; i < quantization.min_values().size() && i < 4; ++i)
        {
            attribute.quantization_min_values[i] = quantization.min_value(i);
        }
        attribute.quantization_range = quantization.range();
    }
    else if (octahedron.InitFromAttribute(*attribute.draco))
    {
        if (attribute.draco->attribute_type() != draco::GeometryAttribute::Type::NORMAL)
        {
            HRZ_LOG_WARNING(
                "Draco attribute {} is octahedron compressed, but is not a normal. "
                "This is not supported.",
                attribute.draco->unique_id());

            // Weird stuff is going to happen!
            attribute.compression = Mesh::Attribute::Compression::NONE;
        }
        else
        {
            attribute.compression = Mesh::Attribute::Compression::OCT_ENCODED;
            attribute.quantization_bits = octahedron.quantization_bits();
            attribute.quantization_range = 2;
        }
    }
    else
    {
        attribute.compression = Mesh::Attribute::Compression::NONE;
    }

    attribute.size = get_vertex_data_type_size(get_vertex_data_type_for_attribute(attribute))
        * attribute.draco->num_components();

    return attribute;
}

size_t determine_attribute_offset(const Attribute& attribute, size_t current_offset)
{
    return hrz::align_up_po2<size_t>(current_offset, attribute.size >= 3 ? 4 : 2);
}

template<std::integral T>
void copy_compressed_value(
    const uint64_t values[4],
    uint8_t component_count,
    uint32_t /* quantization_bits */,
    std::byte* dst)
{
    T v[4];
    for (unsigned int i = 0; i < component_count; ++i)
    {
        v[i] = static_cast<T>(values[i]);
    }
    std::memcpy(dst, v, sizeof(T) * component_count);
}

void copy_compressed_value_truncated(
    const uint64_t values[4],
    uint8_t component_count,
    uint32_t quantization_bits,
    std::byte* dst)
{
    // Only attribute values up to 32-bit wide are supported.
    // Values wider than that are right-shifted to fit in 32 bits.
    // This changes how the values must be scaled later on.

    const uint32_t right_shift = quantization_bits - 32;
    uint32_t u32_values[4];
    for (unsigned int i = 0; i < component_count; ++i)
    {
        u32_values[i] = (uint32_t)(values[i] >> right_shift);
    }
    std::memcpy(dst, u32_values, sizeof(uint32_t) * component_count);
}

auto get_copy_compressed_value_fn(uint32_t bits)
{
    if (bits <= 8)
    {
        return &copy_compressed_value<uint8_t>;
    }
    else if (bits <= 16)
    {
        return &copy_compressed_value<uint16_t>;
    }
    else if (bits <= 32)
    {
        return &copy_compressed_value<uint32_t>;
    }
    else
    {
        assert(bits <= 64);
        return &copy_compressed_value_truncated;
    }
}

template<bool kUpdateBbox>
void copy_attribute_values(
    const Attribute& attribute,
    uint8_t /* component_count */,
    std::byte* vertex_buffer,
    size_t vertex_count,
    size_t stride,
    lm::bbox3& bbox)
{
    for (unsigned int i = 0; i < vertex_count; ++i)
    {
        const auto index = attribute.draco->mapped_index(draco::PointIndex(i));
        std::byte* dst = vertex_buffer + stride * i;

        attribute.draco->GetValue(index, (void*)dst);

        if constexpr (kUpdateBbox)
        {
            lm::vec3 values;
            attribute.draco->ConvertValue<float>(index, 3, values.m);
            bbox = lm::expand(bbox, values);
        }
    }
}

// When TStorage is an integral type, we don't go through slow Draco functions.
// But you have to make sure they correspond exactly to the stored type.
// This is to avoid having too many permutations, but still fast-ish reads.
template<typename TStorage>
void read_quantized_value(
    const draco::PointAttribute& attribute,
    draco::AttributeValueIndex index,
    uint8_t component_count,
    uint64_t values[4])
{
    if constexpr (std::is_void_v<TStorage>)
    {
        attribute.ConvertValue<uint64_t>(index, component_count, values);
    }
    else
    {
        // We check that we didn't monomorphize incorrectly
        assert(draco::DataTypeLength(attribute.data_type()) == sizeof(TStorage));

        TStorage stored[4];
        std::memcpy(stored, attribute.GetAddress(index), sizeof(TStorage) * component_count);
        for (unsigned int c = 0; c < component_count; ++c)
        {
            values[c] = static_cast<uint64_t>(stored[c]);
        }
    }
}

using CopyCompressedValueFn = void(
    const uint64_t values[4],
    uint8_t component_count,
    uint32_t quantization_bits,
    std::byte* dst);

// When TDst is an integral type, we monomorphize the copy_compressed_value function
// instead of going through a function pointer. This is to avoid having too many
// permutations, but still allow inlining in common cases.
template<typename TDst>
void write_quantized_value(
    const uint64_t values[4],
    uint8_t component_count,
    uint32_t quantization_bits,
    std::byte* dst,
    [[maybe_unused]] hrz::function_ref<CopyCompressedValueFn> copy_compressed_value_fn)
{
    if constexpr (std::is_void_v<TDst>)
    {
        copy_compressed_value_fn(values, component_count, quantization_bits, dst);
    }
    else
    {
        copy_compressed_value<TDst>(values, component_count, quantization_bits, dst);
    }
}

// The presence of TStorage and TDst control the monomorphization of the read and
// write functions. See comments above. They have to be either both void or both
// non-void, otherwise the code will not compile.
// The same incariants as explained in the read_quantized_value and
// write_quantized_value functions apply.
template<typename TStorage, typename TDst>
void copy_octahedral_attribute_values(
    const Attribute& attribute,
    uint8_t component_count,
    std::byte* vertex_buffer,
    size_t vertex_count,
    size_t stride,
    lm::bbox3& /* bbox */)
{
    static_assert(std::is_void_v<TStorage> == std::is_void_v<TDst>);

    const auto copy_compressed_value_fn = get_copy_compressed_value_fn(attribute.quantization_bits);

    for (unsigned int i = 0; i < vertex_count; ++i)
    {
        const auto index = attribute.draco->mapped_index(draco::PointIndex(i));
        std::byte* dst = vertex_buffer + stride * i;

        uint64_t values[4]{};
        read_quantized_value<TStorage>(*attribute.draco, index, component_count, values);

        const int32_t bits = attribute.quantization_bits;
        write_quantized_value<TDst>(values, component_count, bits, dst, copy_compressed_value_fn);
    }
}

// The presence of TStorage and TDst control the monomorphization of the read and
// write functions. See comments above. They have to be either both void or both
// non-void, otherwise the code will not compile.
// The same incariants as explained in the read_quantized_value and
// write_quantized_value functions apply.
template<typename TStorage, typename TDst, bool kUpdateBbox>
void copy_quantized_attribute_values(
    const Attribute& attribute,
    uint8_t component_count,
    std::byte* vertex_buffer,
    size_t vertex_count,
    size_t stride,
    lm::bbox3& bbox)
{
    static_assert(std::is_void_v<TStorage> == std::is_void_v<TDst>);

    const auto copy_compressed_value_fn = get_copy_compressed_value_fn(attribute.quantization_bits);

    for (unsigned int i = 0; i < vertex_count; ++i)
    {
        const auto index = attribute.draco->mapped_index(draco::PointIndex(i));
        std::byte* dst = vertex_buffer + stride * i;

        uint64_t values[4];
        read_quantized_value<TStorage>(*attribute.draco, index, component_count, values);

        const int32_t bits = attribute.quantization_bits;
        write_quantized_value<TDst>(values, component_count, bits, dst, copy_compressed_value_fn);

        if constexpr (kUpdateBbox)
        {
            // The method `PointCloud::ComputeBoundingBox()` exists, but
            // returns transformed values when `SetSkipAttributeTransform()`
            // has been called for the attribute.
            // So we have to compute the positions here instead, in order
            // to be able to return the actual bounding box from the job.

            const auto& mins = attribute.quantization_min_values;
            const float range = attribute.quantization_range;
            const float scale = range / (float)((1 << bits) - 1);

            lm::vec3 float_values;
            for (unsigned int c = 0; c < 3 && c < component_count; ++c)
            {
                float_values.m[c] = (float)values[c] * scale + mins[c];
            }
            bbox = lm::expand(bbox, float_values);
        }
    }
}

template<typename TOut, bool kUpdateBbox = false>
void copy_convert_attribute_values(
    const Attribute& attribute,
    uint8_t component_count,
    std::byte* vertex_buffer,
    size_t vertex_count,
    size_t stride,
    lm::bbox3& bbox)
{
    assert(component_count > 0 && component_count <= 4);
    assert(!kUpdateBbox || component_count >= 3);

    for (size_t i = 0; i < vertex_count; ++i)
    {
        const auto index = attribute.draco->mapped_index(draco::PointIndex(i));
        std::byte* dst = vertex_buffer + stride * i;

        TOut data[4]{};
        attribute.draco->ConvertValue<TOut>(index, component_count, data);
        std::memcpy(dst, data, sizeof(TOut) * component_count);

        if constexpr (kUpdateBbox)
        {
            const lm::vec3 pt((float)data[0], (float)data[1], (float)data[2]);
            bbox = lm::expand(bbox, pt);
        }
    }
}

template<typename TStorage, bool kUpdateBbox>
auto get_copy_quantized_attribute_values_fn(uint32_t bits)
{
    if constexpr (std::is_void_v<TStorage>)
    {
        return &copy_quantized_attribute_values<void, void, kUpdateBbox>;
    }
    else
    {
        assert(bits <= 8 * sizeof(TStorage));
        if (bits <= 8) return &copy_quantized_attribute_values<TStorage, uint8_t, kUpdateBbox>;
        if (bits <= 16) return &copy_quantized_attribute_values<TStorage, uint16_t, kUpdateBbox>;
        return &copy_quantized_attribute_values<TStorage, uint32_t, kUpdateBbox>;
    }
}

template<typename TStorage>
auto get_copy_octahedral_attribute_values_fn(uint32_t bits)
{
    if constexpr (std::is_void_v<TStorage>)
    {
        return &copy_octahedral_attribute_values<void, void>;
    }
    else
    {
        assert(bits <= 8 * sizeof(TStorage));
        if (bits <= 8) return &copy_octahedral_attribute_values<TStorage, uint8_t>;
        if (bits <= 16) return &copy_octahedral_attribute_values<TStorage, uint16_t>;
        return &copy_octahedral_attribute_values<TStorage, uint32_t>;
    }
}

using CopyAttributeValuesFn = void(
    const Attribute&,
    uint8_t component_count,
    std::byte* dst,
    size_t count,
    size_t stride,
    lm::bbox3&);

/**
 * The returned bounding box is only valid for the POSITION vertex attribute.
 */
lm::bbox3 add_attribute_to_response(
    const Attribute& attribute,
    size_t vertex_count,
    std::byte* vertex_buffer,
    size_t stride)
{
    HRZ_SCOPED_SAMPLE("add attribute to response");

    const bool update_bbox =
        attribute.draco->attribute_type() == draco::GeometryAttribute::Type::POSITION;
    const auto data_type = attribute.draco->data_type();
    const auto component_count = attribute.draco->num_components();

    const auto copy_func = hrz::dispatch_bool<CopyAttributeValuesFn*>(
        update_bbox,
        [&]<bool kUpdateBbox>(std::bool_constant<kUpdateBbox>)
        {
            switch (attribute.compression)
            {
                case Mesh::Attribute::Compression::NONE:
                    switch (data_type)
                    {
                        // 64-bit attributes are not supported in the rest of the engine,
                        // so they are converted to 32 bit here.
                        case draco::DataType::DT_INT64:
                            return &copy_convert_attribute_values<int32_t, kUpdateBbox>;
                        case draco::DataType::DT_UINT64:
                            return &copy_convert_attribute_values<uint32_t, kUpdateBbox>;
                        case draco::DataType::DT_FLOAT64:
                            return &copy_convert_attribute_values<float, kUpdateBbox>;
                        default: return &copy_attribute_values<kUpdateBbox>;
                    }
                case Mesh::Attribute::Compression::QUANTIZED:
                    switch (data_type)
                    {
                        // It's an implementation detail that after skipping transforms,
                        // quantized values are stored on 32 bits. So we can't rely on that
                        // but we still can optimize those most common cases, because we
                        // still know what happens.
                        case draco::DataType::DT_INT32:
                            return get_copy_quantized_attribute_values_fn<int32_t, kUpdateBbox>(
                                attribute.quantization_bits);
                        case draco::DataType::DT_UINT32:
                            return get_copy_quantized_attribute_values_fn<uint32_t, kUpdateBbox>(
                                attribute.quantization_bits);
                        default:
                            return get_copy_quantized_attribute_values_fn<void, kUpdateBbox>(
                                attribute.quantization_bits);
                    }
                case Mesh::Attribute::Compression::OCT_ENCODED:
                    switch (data_type)
                    {
                        // Same as above, we optimize the most common cases.
                        case draco::DataType::DT_INT32:
                            return get_copy_octahedral_attribute_values_fn<int32_t>(
                                attribute.quantization_bits);
                        case draco::DataType::DT_UINT32:
                            return get_copy_octahedral_attribute_values_fn<uint32_t>(
                                attribute.quantization_bits);
                        default:
                            return get_copy_octahedral_attribute_values_fn<void>(
                                attribute.quantization_bits);
                    }
                default:
                    assert(false && "Unhandled case");
                    return &copy_attribute_values<kUpdateBbox>;
            }
        });

    lm::bbox3 bbox = lm::bbox3::invalid();
    copy_func(attribute, component_count, vertex_buffer, vertex_count, stride, bbox);
    return bbox;
}

void add_compression_params_to_response(
    const Attribute& mesh_attribute,
    Mesh::Attribute& response_attribute)
{
    response_attribute.compression = mesh_attribute.compression;
    response_attribute.quantization_bits = std::min(mesh_attribute.quantization_bits, (uint32_t)32);
    for (int i = 0; i < mesh_attribute.draco->num_components() && i < 4; ++i)
    {
        response_attribute.quantization_mins.push_back(mesh_attribute.quantization_min_values[i]);
    }
    response_attribute.quantization_range = mesh_attribute.quantization_range;
}

template<typename T>
std::optional<hrz::blobs::BlobHandle> add_indices_to_response(
    const draco::Mesh* mesh,
    hrz::BlobAllocator* blob_allocator,
    const hrz::monitoring::ResourceOwner& resource_owner)
{
    HRZ_SCOPED_SAMPLE("add indices to response");

    auto blob = hrz::blobs::allocate_blob_sync(blob_allocator, mesh->num_faces() * 3 * sizeof(T));
    if (!blob.has_value()) return std::nullopt;

    hrz::blobs::register_metadata(
        blob_allocator, blob.value(), "type"_ss, "Draco mesh index buffer"_ss);
    hrz::blobs::register_owner(blob_allocator, blob.value(), resource_owner);

    {
        auto index_buffer = blob->get_mutable_data();

        for (unsigned int i = 0; i < mesh->num_faces(); ++i)
        {
            const auto& face = mesh->face(draco::FaceIndex(i));
            for (unsigned int j = 0; j < 3; ++j)
            {
                T value = face[j].value();
                std::memcpy(index_buffer.data() + (i * 3 + j) * sizeof(T), &value, sizeof(T));
            }
        }
    }

    return {blob};
}

} // namespace

namespace hrz_jobs::decompress_draco_mesh
{

hrz_jobs::JobResult run(
    const hrz::blobs::BlobHandle& compressed_mesh,
    Mesh& response,
    const JobContext& context)
{
    HRZ_SCOPED_SAMPLE("decompress draco mesh");

    const auto compressed_mesh_data = compressed_mesh.get_data();
    draco::DecoderBuffer buffer;
    buffer.Init((const char*)compressed_mesh_data.data(), compressed_mesh_data.size());

    const auto geometry_type = draco::Decoder::GetEncodedGeometryType(&buffer);

    if (!geometry_type.ok())
    {
        HRZ_LOG_ERROR(
            "Error while decoding compressed mesh: {}", geometry_type.status().error_msg_string());
        return hrz_jobs::JobResult::FAILURE;
    }

    if (geometry_type.value() != draco::TRIANGULAR_MESH)
    {
        HRZ_LOG_ERROR("Error: Only triangular meshes are supported");
        return hrz_jobs::JobResult::FAILURE;
    }

    draco::Decoder decoder;
    decoder.SetSkipAttributeTransform(draco::GeometryAttribute::POSITION);
    decoder.SetSkipAttributeTransform(draco::GeometryAttribute::NORMAL);
    decoder.SetSkipAttributeTransform(draco::GeometryAttribute::TEX_COORD);
    // Colours are usually already in RGBA8 format, which is optimal.
    const auto mesh_or_error = decoder.DecodeMeshFromBuffer(&buffer);

    if (!mesh_or_error.ok())
    {
        HRZ_LOG_ERROR(
            "Error while decompressing mesh: {}", mesh_or_error.status().error_msg_string());
        return hrz_jobs::JobResult::FAILURE;
    }

    auto mesh = mesh_or_error.value().get();
    const uint32_t vertex_count = mesh->num_points();

    std::vector<Attribute> attributes;
    attributes.reserve((size_t)mesh->num_attributes());

    for (int i = 0; i < mesh->num_attributes(); ++i)
    {
        attributes.push_back(get_mesh_attribute(mesh, i));
    }

    std::ranges::sort(
        attributes, [](const Attribute& a, const Attribute& b) { return a.size > b.size; });

    size_t vertex_stride = 0;
    {
        // Align attributes of 4 bytes of more on 4 bytes.
        // Align smaller attributes on 2 bytes.

        size_t current_offset = 0;
        std::vector<bool> placed_attributes(attributes.size(), false);
        for (unsigned int i = 0; i < attributes.size(); ++i)
        {
            if (placed_attributes[i]) continue;
            auto& attribute_i = attributes.at(i);
            attribute_i.offset = determine_attribute_offset(attribute_i, current_offset);
            placed_attributes[i] = true;
            current_offset = attribute_i.offset + attribute_i.size;

            const size_t to_next_4 = hrz::align_up_po2<size_t>(current_offset, 4) - current_offset;

            // Try to squeeze a small attribute in the leftover space.
            for (unsigned int j = 0; j < attributes.size(); ++j)
            {
                if (placed_attributes[j]) continue;
                auto& attribute_j = attributes.at(j);
                if (attribute_j.size <= to_next_4)
                {
                    attribute_j.offset = determine_attribute_offset(attribute_j, current_offset);
                    placed_attributes[j] = true;
                    current_offset = attribute_j.offset + attribute_j.size;
                    break;
                }
            }
        }
        vertex_stride = hrz::align_up_po2<size_t>(current_offset, 4);
    }

    const size_t total_buffer_size = vertex_stride * vertex_count;

    auto vertex_data_blob =
        hrz::blobs::allocate_blob_sync(context.get_blob_allocator(), total_buffer_size);
    if (!vertex_data_blob.has_value())
    {
        return hrz_jobs::JobResult::FAILURE;
    }

    hrz::blobs::register_metadata(
        context.get_blob_allocator(), vertex_data_blob.value(), "type", "Draco mesh vertex buffer");
    hrz::blobs::register_owner(
        context.get_blob_allocator(), vertex_data_blob.value(), context.get_resource_owner());

    lm::bbox3 bounding_box = lm::bbox3::invalid();

    {
        auto vertex_buffer = vertex_data_blob->get_mutable_data();

        for (const auto& attribute : attributes)
        {
            std::byte* dst = vertex_buffer.data() + attribute.offset;
            const auto attribute_bbox =
                add_attribute_to_response(attribute, vertex_count, dst, vertex_stride);

            if (attribute.draco->attribute_type() == draco::GeometryAttribute::Type::POSITION)
            {
                bounding_box = attribute_bbox;
            }
        }
    }

    response.vertex_data = std::move(vertex_data_blob.value());

    std::optional<hrz::blobs::BlobHandle> indices_blob = std::nullopt;
    uint32_t index_count = mesh->num_faces() * 3;
    if (index_count <= std::numeric_limits<uint8_t>::max())
    {
        indices_blob = add_indices_to_response<uint8_t>(
            mesh, context.get_blob_allocator(), context.get_resource_owner());
        response.index_type = Mesh::IndexType::UBYTE;
    }
    else if (index_count <= std::numeric_limits<uint16_t>::max())
    {
        indices_blob = add_indices_to_response<uint16_t>(
            mesh, context.get_blob_allocator(), context.get_resource_owner());
        response.index_type = Mesh::IndexType::USHORT;
    }
    else if (index_count <= std::numeric_limits<uint32_t>::max())
    {
        indices_blob = add_indices_to_response<uint32_t>(
            mesh, context.get_blob_allocator(), context.get_resource_owner());
        response.index_type = Mesh::IndexType::UINT;
    }
    else
    {
        HRZ_LOG_ERROR("Too many indices: {}", index_count);
        return hrz_jobs::JobResult::FAILURE;
    }
    if (indices_blob.has_value())
    {
        response.index_data = std::move(indices_blob.value());
        response.index_count = index_count;
    }
    else
    {
        return hrz_jobs::JobResult::FAILURE;
    }

    for (const auto& mesh_attribute : attributes)
    {
        Mesh::Attribute response_attribute;

        response_attribute.id = mesh_attribute.draco->unique_id();
        response_attribute.type = convert_vertex_type(mesh_attribute.draco->attribute_type());
        response_attribute.normalized = mesh_attribute.draco->normalized();
        response_attribute.data_type = get_vertex_data_type_for_attribute(mesh_attribute);
        response_attribute.component_count = mesh_attribute.draco->num_components();
        response_attribute.offset = mesh_attribute.offset;
        response_attribute.stride = vertex_stride;
        add_compression_params_to_response(mesh_attribute, response_attribute);

        assert(
            response_attribute.offset + response_attribute.stride * (vertex_count - 1)
                + mesh_attribute.size
            <= total_buffer_size);

        response.attributes.push_back(response_attribute);
    }

    response.bounding_box = bounding_box;

    return hrz_jobs::JobResult::SUCCESS;
}

} // namespace hrz_jobs::decompress_draco_mesh
