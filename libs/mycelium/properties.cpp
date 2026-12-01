// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "mycelium/properties.h"

#include "mycelium/backend.h"

#include <type_traits>

namespace
{

template<typename T, bool kIsNormalized, bool kIsScaled>
constexpr bool kIsInteger = std::integral<T> && !kIsNormalized && !kIsScaled;

inline bool is_signed_integer_backing_type(my::VertexFormat format)
{
#define VERTEX_FORMAT_INFO(name, backing_type, components, is_normalized, is_scaled, ...) \
    std::is_signed_v<backing_type>&&std::is_integral_v<backing_type>,
    static constexpr bool mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return false;
    }
}

} // anonymous namespace

namespace my
{

VertexFormat to_normalized(VertexFormat format)
{
#define VERTEX_FORMAT_INFO(                                                                  \
    name, backing_type, components, is_normalized, is_scaled, to_normalized, to_scaled, ...) \
    VertexFormat::to_normalized,
    static constexpr VertexFormat mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return VertexFormat::Int8;
    }
}

VertexFormat to_scaled(VertexFormat format)
{
#define VERTEX_FORMAT_INFO(                                                                  \
    name, backing_type, components, is_normalized, is_scaled, to_normalized, to_scaled, ...) \
    VertexFormat::to_scaled,
    static constexpr VertexFormat mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return VertexFormat::Int8;
    }
}

size_t vertex_size(VertexFormat format)
{
#define VERTEX_FORMAT_INFO(                                                                  \
    name, backing_type, components, is_normalized, is_scaled, to_normalized, to_scaled, ...) \
    sizeof(backing_type) * components,
    static constexpr size_t mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return 0;
    }
}

VertexFormat to_vector_size(VertexFormat format, unsigned int component_count)
{
#define VERTEX_FORMAT_INFO(                                                                     \
    name, backing_type, components, is_normalized, is_scaled, to_normalized, to_scaled, v1, v2, \
    v3, v4)                                                                                     \
    case VertexFormat::name:                                                                    \
        switch (component_count)                                                                \
        {                                                                                       \
            case 1: return VertexFormat::v1;                                                    \
            case 2: return VertexFormat::v2;                                                    \
            case 3: return VertexFormat::v3;                                                    \
            case 4: return VertexFormat::v4;                                                    \
            default: break;                                                                     \
        }                                                                                       \
        break;
    switch (format)
    {
        MY_LIST_VERTEX_FORMAT_INFO
    }
#undef VERTEX_FORMAT_INFO
    assert(!"Unknown vertex format");
    return format;
}

bool is_normalized(VertexFormat format)
{
#define VERTEX_FORMAT_INFO(name, backing_type, components, is_normalized, is_scaled, ...) \
    is_normalized,
    static constexpr bool mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return false;
    }
}

bool is_scaled(VertexFormat format)
{
#define VERTEX_FORMAT_INFO(name, backing_type, components, is_normalized, is_scaled, ...) is_scaled,
    static constexpr bool mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return false;
    }
}

bool is_integer(VertexFormat format)
{
#define VERTEX_FORMAT_INFO(name, backing_type, components, is_normalized, is_scaled, ...) \
    kIsInteger<backing_type, is_normalized, is_scaled>,
    static constexpr bool mapping[] = {MY_LIST_VERTEX_FORMAT_INFO};
#undef VERTEX_FORMAT_INFO

    if (static_cast<size_t>(format) < std::extent_v<decltype(mapping)>)
    {
        return mapping[static_cast<size_t>(format)];
    }
    else
    {
        assert(!"Unknown vertex format");
        return false;
    }
}

double normalization_divisor(VertexFormat format)
{
    format = to_vector_size(format, 1);
    if (!is_normalized(format))
    {
        return 1.0;
    }

    // Now we know it's a normalized integer format with 1 component.
    const auto bits = vertex_size(format) * 8;

    if (is_signed_integer_backing_type(format))
    {
        return static_cast<double>((uint64_t{1} << (bits - 1)) - 1);
    }
    else
    {
        return static_cast<double>((uint64_t{1} << bits) - 1);
    }
}

} // namespace my
