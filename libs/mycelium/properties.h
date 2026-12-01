// SPDX-FileCopyrightText: Copyright 2025 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "mycelium/backend.h"

#include <assert.h>

namespace my
{

template<typename T>
concept VertexFormatApplyFunctor = requires(T t) {
    { t.template apply<int8_t, 1, false, true>() } -> std::same_as<void>;
};

template<VertexFormatApplyFunctor F>
void apply_vertex_format(VertexFormat format, F&& func)
{
#define VERTEX_FORMAT_INFO(name, backing_type, components, is_normalized, is_scaled, ...) \
    case VertexFormat::name:                                                              \
        std::forward<F>(func)                                                             \
            .template apply<backing_type, components, is_normalized, is_scaled>();        \
        break;
    switch (format)
    {
        MY_LIST_VERTEX_FORMAT_INFO
    }
#undef VERTEX_FORMAT_INFO
}

// Equivalent normalized format for normalizable and non-scaled integer formats.
// Otherwise returns the same format.
VertexFormat to_normalized(VertexFormat format);

// Equivalent scaled format for non-normalized and non-scaled integer formats.
// Otherwise returns the same format.
VertexFormat to_scaled(VertexFormat format);

// Equivalent vector format with the given number of components.
VertexFormat to_vector_size(VertexFormat format, unsigned int component_count);

// Returns the size in bytes of a single vertex with the given format.
size_t vertex_size(VertexFormat format);

bool is_normalized(VertexFormat format);
bool is_scaled(VertexFormat format);
bool is_integer(VertexFormat format);

// Returns the divisor used to normalize an integer-normalized vertex format
// to its GPU representation ([0-1] or [-1,1] depending on the signedness of
// the format).
double normalization_divisor(VertexFormat format);

constexpr size_t index_size(IndexType type)
{
    switch (type)
    {
        using enum IndexType;
        case UByte: return 1;
        case UShort: return 2;
        case UInt: return 4;
        default: assert(!"Unknown index type"); return 0;
    }
}

constexpr bool is_format_compressed(TextureFormat format)
{
    switch (format)
    {
        using enum TextureFormat;
        case RGB_BC1:
        case RGBA_BC1:
        case RGBA_BC2:
        case RGBA_BC3:
        case RGBA_BC7:
        case RGB_ETC1:
        case RGB_ETC2:
        case RGBA_ETC2_EAC:
        case RGB_PVRTC1_4BPP:
        case RGBA_PVRTC1_4BPP:
        case RGBA_PVRTC2_4BPP:
        case RGBA_ASTC_4x4:
        case SRGB_BC1:
        case SRGBA_BC1:
        case SRGBA_BC2:
        case SRGBA_BC3:
        case SRGBA_BC7:
        case SRGB_ETC1:
        case SRGB_ETC2:
        case SRGBA_ETC2_EAC:
        case SRGB_PVRTC1_4BPP:
        case SRGBA_PVRTC1_4BPP:
        case SRGBA_PVRTC2_4BPP:
        case SRGBA_ASTC_4x4: return true;
        default: return false;
    }
}

// Don't use this function to compute the byte size of textures, because
// of compressed formats. Instead, create a TextureLayout and use its
// method for computing the size.
constexpr size_t format_external_pixel_byte_size(TextureFormat format)
{
    switch (format)
    {
        using enum TextureFormat;
        case RGB_BC1:           // Actually 4 bits per pixel
        case RGB_ETC1:          // Actually 4 bits per pixel
        case RGB_ETC2:          // Actually 4 bits per pixel
        case RGB_PVRTC1_4BPP:   // Actually 4 bits per pixel
        case RGBA_PVRTC1_4BPP:  // Actually 4 bits per pixel
        case RGBA_PVRTC2_4BPP:  // Actually 4 bits per pixel
        case SRGB_BC1:          // Actually 4 bits per pixel
        case SRGB_ETC1:         // Actually 4 bits per pixel
        case SRGB_ETC2:         // Actually 4 bits per pixel
        case SRGB_PVRTC1_4BPP:  // Actually 4 bits per pixel
        case SRGBA_PVRTC1_4BPP: // Actually 4 bits per pixel
        case SRGBA_PVRTC2_4BPP: // Actually 4 bits per pixel
            return 1;
        case R8:
        case R8I:
        case R8UI:
        case RGBA_BC1:
        case RGBA_BC2:
        case RGBA_BC3:
        case RGBA_BC7:
        case RGBA_ETC2_EAC:
        case RGBA_ASTC_4x4:
        case SRGBA_BC1:
        case SRGBA_BC2:
        case SRGBA_BC3:
        case SRGBA_BC7:
        case SRGBA_ETC2_EAC:
        case SRGBA_ASTC_4x4: return 1;
        case R16F:
        case R16I:
        case R16UI:
        case RG8:
        case RG8I:
        case RG8UI:
        case Depth16: return 2;
        case RGB8:
        case RGB8I:
        case RGB8UI: return 3;
        case R32F:
        case R32I:
        case R32UI:
        case RG16F:
        case RG16I:
        case RG16UI:
        case RGBA8:
        case RGBA8I:
        case RGBA8UI:
        case SRGBA8:
        case Depth24:
        case Depth32F:
        case Depth24Stencil8: return 4;
        case RGB16I:
        case RGB16UI:
        case RGB16F: return 6;
        case RG32F:
        case RG32I:
        case RG32UI:
        case RGBA16F:
        case RGBA16I:
        case RGBA16UI:
        case Depth32FStencil8: return 8;
        case RGB32F:
        case RGB32I:
        case RGB32UI: return 12;
        case RGBA32F:
        case RGBA32I:
        case RGBA32UI: return 16;
        default:
        {
            assert(!"Unknown texture format");
            return 0;
        }
    }
}

// The values returned by this function are educated guesses.
// Do not use with compressed texture formats.
constexpr size_t format_internal_pixel_byte_size(TextureFormat format)
{
    switch (format)
    {
        using enum TextureFormat;
        case RGB_BC1:           // Actually 4 bits per pixel
        case RGB_ETC1:          // Actually 4 bits per pixel
        case RGB_ETC2:          // Actually 4 bits per pixel
        case RGB_PVRTC1_4BPP:   // Actually 4 bits per pixel
        case RGBA_PVRTC1_4BPP:  // Actually 4 bits per pixel
        case RGBA_PVRTC2_4BPP:  // Actually 4 bits per pixel
        case SRGB_BC1:          // Actually 4 bits per pixel
        case SRGB_ETC1:         // Actually 4 bits per pixel
        case SRGB_ETC2:         // Actually 4 bits per pixel
        case SRGB_PVRTC1_4BPP:  // Actually 4 bits per pixel
        case SRGBA_PVRTC1_4BPP: // Actually 4 bits per pixel
        case SRGBA_PVRTC2_4BPP: // Actually 4 bits per pixel
            return 1;
        case R8:
        case R8I:
        case R8UI:
        case RGBA_BC1:
        case RGBA_BC2:
        case RGBA_BC3:
        case RGBA_BC7:
        case RGBA_ETC2_EAC:
        case RGBA_ASTC_4x4:
        case SRGBA_BC1:
        case SRGBA_BC2:
        case SRGBA_BC3:
        case SRGBA_BC7:
        case SRGBA_ETC2_EAC:
        case SRGBA_ASTC_4x4: return 1;
        case R16F:
        case R16I:
        case R16UI:
        case RG8:
        case RG8I:
        case RG8UI:
        case Depth16: return 2;
        case RGB8:
        case RGB8I:
        case RGB8UI:
        case R32F:
        case R32I:
        case R32UI:
        case RG16F:
        case RG16I:
        case RG16UI:
        case RGBA8:
        case RGBA8I:
        case RGBA8UI:
        case Depth24:
        case Depth32F:
        case Depth24Stencil8:
        case SRGBA8: return 4;
        case RGB16I:
        case RGB16UI:
        case RGB16F:
        case RG32F:
        case RG32I:
        case RG32UI:
        case RGBA16F:
        case RGBA16I:
        case RGBA16UI:
        case Depth32FStencil8: return 8;
        case RGB32F:
        case RGB32I:
        case RGB32UI:
        case RGBA32F:
        case RGBA32I:
        case RGBA32UI: return 16;
        default:
        {
            assert(!"Unknown texture format");
            return 0;
        }
    }
}

constexpr size_t format_channel_count(TextureFormat format)
{
    switch (format)
    {
        using enum TextureFormat;
        case R8:
        case R8I:
        case R8UI:
        case R16F:
        case R16I:
        case R16UI:
        case R32F:
        case R32I:
        case R32UI:
        case Depth16:
        case Depth24:
        case Depth32F: return 1;
        case RG8:
        case RG8I:
        case RG8UI:
        case RG16F:
        case RG16I:
        case RG16UI:
        case RG32F:
        case RG32I:
        case RG32UI:
        case Depth24Stencil8:
        case Depth32FStencil8: return 2;
        case RGB8:
        case RGB8I:
        case RGB8UI:
        case RGB16I:
        case RGB16UI:
        case RGB16F:
        case RGB32F:
        case RGB32I:
        case RGB32UI:
        case RGB_BC1:
        case RGB_ETC1:
        case RGB_ETC2:
        case RGB_PVRTC1_4BPP:
        case SRGB_ETC1:
        case SRGB_ETC2:
        case SRGB_PVRTC1_4BPP: return 3;
        case RGBA8:
        case RGBA8I:
        case RGBA8UI:
        case RGBA16F:
        case RGBA16I:
        case RGBA16UI:
        case RGBA32F:
        case RGBA32I:
        case RGBA32UI:
        case RGBA_BC1:
        case RGBA_BC2:
        case RGBA_BC3:
        case RGBA_BC7:
        case RGBA_ETC2_EAC:
        case RGBA_PVRTC1_4BPP:
        case RGBA_PVRTC2_4BPP:
        case RGBA_ASTC_4x4:
        case SRGBA8:
        case SRGB_BC1:
        case SRGBA_BC1:
        case SRGBA_BC2:
        case SRGBA_BC3:
        case SRGBA_BC7:
        case SRGBA_ETC2_EAC:
        case SRGBA_PVRTC1_4BPP:
        case SRGBA_PVRTC2_4BPP:
        case SRGBA_ASTC_4x4: return 4;
        default:
        {
            assert(!"Unknown texture format");
            return 0;
        }
    }
}

constexpr const char* format_str(TextureFormat format)
{
    switch (format)
    {
        using enum TextureFormat;
        case R8: return "R8";
        case R8I: return "R8I";
        case R8UI: return "R8UI";
        case R16F: return "R16F";
        case R16I: return "R16I";
        case R16UI: return "R16UI";
        case RG8: return "RG8";
        case RG8I: return "RG8I";
        case RG8UI: return "RG8UI";
        case Depth16: return "Depth16";
        case RGB8: return "RGB8";
        case RGB8I: return "RGB8I";
        case RGB8UI: return "RGB8UI";
        case R32F: return "R32F";
        case R32I: return "R32I";
        case R32UI: return "R32UI";
        case RG16F: return "RG16F";
        case RG16I: return "RG16I";
        case RG16UI: return "RG16UI";
        case RGBA8: return "RGBA8";
        case RGBA8I: return "RGBA8I";
        case RGBA8UI: return "RGBA8UI";
        case Depth24: return "Depth24";
        case Depth32F: return "Depth32F";
        case Depth24Stencil8: return "Depth24Stencil8";
        case RGB16I: return "RGB16I";
        case RGB16UI: return "RGB16UI";
        case RGB16F: return "RGB16F";
        case RG32F: return "RG32F";
        case RG32I: return "RG32I";
        case RG32UI: return "RG32UI";
        case RGBA16F: return "RGBA16F";
        case RGBA16I: return "RGBA16I";
        case RGBA16UI: return "RGBA16UI";
        case Depth32FStencil8: return "Depth32FStencil8";
        case RGB32F: return "RGB32F";
        case RGB32I: return "RGB32I";
        case RGB32UI: return "RGB32UI";
        case RGBA32F: return "RGBA32F";
        case RGBA32I: return "RGBA32I";
        case RGBA32UI: return "RGBA32UI";
        case RGB_BC1: return "RGB_BC1";
        case RGBA_BC1: return "RGBA_BC1";
        case RGBA_BC2: return "RGBA_BC2";
        case RGBA_BC3: return "RGBA_BC3";
        case RGBA_BC7: return "RGBA_BC7";
        case RGB_ETC1: return "RGB_ETC1";
        case RGB_ETC2: return "RGB_ETC2";
        case RGBA_ETC2_EAC: return "RGBA_ETC2_EAC";
        case RGB_PVRTC1_4BPP: return "RGB_PVRTC1_4BPP";
        case RGBA_PVRTC1_4BPP: return "RGBA_PVRTC1_4BPP";
        case RGBA_PVRTC2_4BPP: return "RGBA_PVRTC2_4BPP";
        case RGBA_ASTC_4x4: return "RGBA_ASTC_4x4";
        case SRGBA8: return "sRGBA8";
        case SRGB_BC1: return "SRGB_BC1";
        case SRGBA_BC1: return "SRGBA_BC1";
        case SRGBA_BC2: return "SRGBA_BC2";
        case SRGBA_BC3: return "SRGBA_BC3";
        case SRGBA_BC7: return "SRGBA_BC7";
        case SRGB_ETC1: return "SRGB_ETC1";
        case SRGB_ETC2: return "SRGB_ETC2";
        case SRGBA_ETC2_EAC: return "SRGBA_ETC2_EAC";
        case SRGB_PVRTC1_4BPP: return "SRGB_PVRTC1_4BPP";
        case SRGBA_PVRTC1_4BPP: return "SRGBA_PVRTC1_4BPP";
        case SRGBA_PVRTC2_4BPP: return "SRGBA_PVRTC2_4BPP";
        case SRGBA_ASTC_4x4: return "SRGBA_ASTC_4x4";
        default:
        {
            return "Unknown format";
        }
    }
}

} // namespace my
