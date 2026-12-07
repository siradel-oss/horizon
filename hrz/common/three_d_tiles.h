// SPDX-FileCopyrightText: Copyright 2020 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "hrz/common/geo.h"
#include "hrz/common/maths.h"
#include "hrz/fnd/inlined_vector.h"
#include "hrz/protocol/attributes/transform.pb.h"

#include <lin_maths.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace hrz::three_d_tiles
{

enum class RefinementType
{
    ADD,
    REPLACE,
};

enum class GltfUpAxis
{
    X,
    Y,
    Z,
};

/**
 * Default volume is a sphere with a negative radius (i.e. no volume).
 */
struct BoundingVolume
{
    using Box = hrz::OrientedBBox3<double>;
    using Sphere = hrz::BSphere<double>;

    struct Region
    {
        GeoVolumeBounds bounds;

        std::optional<Box> box;
        std::optional<Sphere> sphere;
    };

    lm::dvec3 center = {0, 0, 0};
    double radius = -1;
    std::variant<Sphere, Region, Box> volume;
};

/**
 * Precompute some structures, including center and radius,
 * to make spatial computations faster and/or more precise.
 */
void optimize(BoundingVolume& volume);

/**
 * Return the distance between the volume and the ECEF position.
 */
double distance(const BoundingVolume& volume, const lm::dvec3& ecef_pos);

/**
 * Return true if the bounding volume is intersects the space subset defined
 * by the points "below" each plane. (The points whose scalar product with
 * the vector starting from any point of the plane, to which the normal of
 * the plane is added, is negative or zero.)
 *
 * Planes are defined as:
 *     lm::dvec4 p = {a, b, c, d} <-> ax + by + cz + d = 0
 *
 * Planes must be normalised (i.e. norm(xyz) == 1).
 *
 * Additionally, vertices can be passed to the function, in which case an
 * additional test is performed, where if there is a separating axis
 * between the volume and the set of vertices, the volume is considered
 * not to intersect the space subset.
 *
 * See https://iquilezles.org/articles/frustumcorrect/
 *
 * (This additional test is still not fully exhaustive for boxes. But it
 * shouldn't matter too much. See https://stackoverflow.com/a/31789828)
 */
bool intersects_space_subset(
    const BoundingVolume& volume,
    std::span<const lm::dvec4> planes,
    std::span<const lm::dvec3> vertices);

BoundingVolume transform_bounding_volume(
    const BoundingVolume& volume,
    const lm::dmat4& transform,
    const lm::dmat4& root_transform);

size_t compute_hash(const BoundingVolume& volume);

// Computes a point whose occlusion by the horizon implies the occlusion of the whole volume.
// This cannot always be computed, in which case the volume cannot be occluded by the horizon.
std::optional<lm::dvec3> compute_horizon_occlusion_point(const BoundingVolume& volume);

constexpr uint32_t NO_BOUNDING_VOLUME = std::numeric_limits<uint32_t>::max();

struct ThreeDTilesTilesetDescriptor
{
    // SIRADEL_range_request extension
    struct Range
    {
        uint64_t offset;
        uint64_t length;
        std::optional<std::string> mime_type;

        template<typename H>
        friend H AbslHashValue(H h, const Range& range)
        {
            return H::combine(std::move(h), range.offset, range.length, range.mime_type);
        }
    };

    struct Content
    {
        std::string uri;
        std::optional<Range> range;

        // Same as the tile's if the content did not define its own.
        BoundingVolume bounding_volume;

        // Computed from the content bounding volume if there is one, or from the tile's
        // bounding volume otherwise.
        std::optional<lm::dvec3> horizon_occlusion_point;
    };

    struct Tile
    {
        lm::dmat4 transform;
        BoundingVolume bounding_volume;
        std::optional<lm::dvec3> horizon_occlusion_point;
        double geometric_error;
        RefinementType refinement_type;
        // Index in `viewer_bounding_volumes`, or NO_BOUNDING_VOLUME.
        uint32_t viewer_bounding_volume_index = NO_BOUNDING_VOLUME;
        uint32_t parent_index;
        uint32_t child_count;
        uint32_t first_child_link_index;
        uint32_t depth;

        hrz::InlinedVector<Content, 1> contents;
    };

    std::vector<Tile> tiles;
    // Viewer request volumes are rare: storing them apart keeps tiles small.
    std::vector<BoundingVolume> viewer_bounding_volumes;
    uint32_t root_tile_index;
    std::vector<uint32_t> child_links;
    double geometric_error;
    bool allow_gltf_content;
    bool allow_multiple_contents;
    GltfUpAxis gltf_up_axis;
};

enum class AttributeComponentType
{
    BYTE,
    UNSIGNED_BYTE,
    SHORT,
    UNSIGNED_SHORT,
    INT,
    UNSIGNED_INT,
    INT64,
    UNSIGNED_INT64,
    FLOAT,
    DOUBLE,
    STRING,
};

struct AttributeConfig
{
    struct BatchTable
    {
        bool is_feature_id;
    };

    struct VectorDataLayer
    {
    };

    struct BatchClassId
    {
        bool is_feature_id;
    };

    struct BatchClassName
    {
        bool is_feature_id;
    };

    using Source = std::variant<BatchTable, VectorDataLayer, BatchClassId, BatchClassName>;

    std::string name;
    Source source;
    uint32_t attribute_id;
    int style_id;
    hrz_proto::AttributeTransform transform;

    constexpr bool has_batch_table_source() const
    {
        return std::holds_alternative<BatchTable>(source);
    }

    constexpr bool has_batch_class_id_source() const
    {
        return std::holds_alternative<BatchClassId>(source);
    }

    constexpr bool has_batch_class_name_source() const
    {
        return std::holds_alternative<BatchClassName>(source);
    }

    constexpr bool has_vector_data_layer_source() const
    {
        return std::holds_alternative<VectorDataLayer>(source);
    }

    constexpr bool is_feature_id_attribute() const
    {
        if (has_batch_table_source())
        {
            return std::get<BatchTable>(source).is_feature_id;
        }
        else if (has_batch_class_id_source())
        {
            return std::get<BatchClassId>(source).is_feature_id;
        }
        else if (has_batch_class_name_source())
        {
            return std::get<BatchClassName>(source).is_feature_id;
        }
        else
        {
            return false;
        }
    }
};

std::optional<AttributeComponentType> component_type_from_string(std::string_view str);

} // namespace hrz::three_d_tiles
