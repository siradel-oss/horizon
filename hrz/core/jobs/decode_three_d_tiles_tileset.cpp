// SPDX-FileCopyrightText: Copyright 2020 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/common/profiling.h"
#include "hrz/common/three_d_tiles.h"
#include "hrz/core/jobs/context.h"
#include "hrz/core/jobs/job_result.h"
#include "hrz/core/jobs/three_d_tiles_jobs_params.h"
#include "hrz/fnd/char_utils.h"
#include "hrz/fnd/function_ref.h"
#include "hrz/fnd/json_utils.h"
#include "hrz/fnd/log.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <limits>
#include <optional>

namespace
{

namespace json = hrz::json;
using hrz::three_d_tiles::BoundingVolume;
using hrz::three_d_tiles::GltfUpAxis;

#define SUPPORTED_EXTENSIONS                 \
    EXTENSION(3DTILES_content_gltf)          \
    EXTENSION(3DTILES_multiple_contents)     \
    EXTENSION(3DTILES_batch_table_hierarchy) \
    EXTENSION(SIRADEL_range_request)

enum Extension
{

#define EXTENSION(name) Ext_##name,
    SUPPORTED_EXTENSIONS
#undef EXTENSION
};

constexpr const char* kSupportedExtensions[] = {
#define EXTENSION(name) #name,
    SUPPORTED_EXTENSIONS
#undef EXTENSION
};

enum Version
{
    kVersion_1_0,
    kVersion_1_1,
};

constexpr json::EnumVariant<Version> kVersionEnumVariants[] = {
    {"1.0", kVersion_1_0},
    {"1.1", kVersion_1_1},
};

struct TilesetProperties
{
    Version version{};

    // Technically this is legacy (not even 1.0) but some tilesets still use it.
    GltfUpAxis gltf_up_axis;
};

const rapidjson::Value& get_extension_or_null(const rapidjson::Value& json, Extension extension)
{
    return json::get_nested_member_or_null(json, {"extensions", kSupportedExtensions[extension]});
}

std::optional<TilesetProperties> check_json_document(const rapidjson::Document& document)
{
    if (document.HasParseError())
    {
        HRZ_LOG_ERROR(
            "Could not parse 3D Tiles tileset JSON: {}",
            rapidjson::GetParseError_En(document.GetParseError()));
        return std::nullopt;
    }

    const auto& asset_node = json::get_member_or_null(document, "asset");
    if (asset_node.IsNull())
    {
        HRZ_LOG_ERROR("Invalid 3D Tiles tileset JSON");
        return std::nullopt;
    }

    const auto version = json::get_str_enum<Version>(asset_node, "version", kVersionEnumVariants);
    if (!version.has_value())
    {
        HRZ_LOG_ERROR(
            "Unsupported 3D Tiles tileset version: {}",
            json::get_str_or(asset_node, "version", "<missing>"));
        return std::nullopt;
    }

    GltfUpAxis gltf_up_axis = GltfUpAxis::Y;
    if (const auto gltf_up_axis_str = json::get_str(asset_node, "gltfUpAxis");
        gltf_up_axis_str.has_value() && gltf_up_axis_str.value().size() == 1)
    {
        const char gltf_up_axis_char = hrz::ascii_to_lower(gltf_up_axis_str.value()[0]);
        switch (gltf_up_axis_char)
        {
            case 'x': gltf_up_axis = GltfUpAxis::X; break;
            case 'z': gltf_up_axis = GltfUpAxis::Z; break;
            default: break;
        }
    }

    return TilesetProperties{version.value(), gltf_up_axis};
}

lm::dmat4 parse_transform(const rapidjson::Value& transform_node)
{
    if (transform_node.IsNull())
    {
        return lm::dmat4::identity();
    }

    if (!transform_node.IsArray())
    {
        HRZ_LOG_ERROR("Invalid transform definition");
        return lm::dmat4::identity();
    }

    if (lm::dmat4 transform; json::copy_array_values_fixed(transform.e, transform_node))
    {
        return transform;
    }
    else
    {
        HRZ_LOG_ERROR("Invalid transform definition");
        return lm::dmat4::identity();
    }
}

BoundingVolume parse_bounding_volume(const rapidjson::Value& volume_node)
{
    BoundingVolume volume;

    if (const auto& region_node = hrz::json::get_member_or_null(volume_node, "region");
        region_node.IsArray())
    {
        if (std::array<double, 6> values{}; json::copy_array_values_fixed(values, region_node))
        {
            BoundingVolume::Region region;
            region.bounds.west = values[0];
            region.bounds.south = values[1];
            region.bounds.east = values[2];
            region.bounds.north = values[3];
            region.bounds.min_height = values[4];
            region.bounds.max_height = values[5];
            volume.volume = region;
        }
        else
        {
            HRZ_LOG_ERROR("Invalid region bounding volume definition");
        }
    }
    else if (
        const auto& box_node = hrz::json::get_member_or_null(volume_node, "box");
        box_node.IsArray())
    {
        if (std::array<double, 12> values{}; json::copy_array_values_fixed(values, box_node))
        {
#define NORMALIZE_BOX_AXIS(x)                                \
    do                                                       \
    {                                                        \
        const double length = lm::length(half_##x##_axis);   \
        if (length > std::numeric_limits<double>::epsilon()) \
        {                                                    \
            box.x##_axis = half_##x##_axis / length;         \
            box.x##_half_length = length;                    \
        }                                                    \
        else                                                 \
        {                                                    \
            box.x##_axis = {1.0, 0.0, 0.0};                  \
            box.x##_half_length = 0;                         \
        }                                                    \
    } while (0)

            BoundingVolume::Box box;
            box.center = {values[0], values[1], values[2]};
            const lm::dvec3 half_u_axis = {values[3], values[4], values[5]};
            const lm::dvec3 half_v_axis = {values[6], values[7], values[8]};
            const lm::dvec3 half_w_axis = {values[9], values[10], values[11]};
            NORMALIZE_BOX_AXIS(u);
            NORMALIZE_BOX_AXIS(v);
            NORMALIZE_BOX_AXIS(w);
            volume.volume = box;

#undef NORMALIZE_BOX_AXIS
        }
        else
        {
            HRZ_LOG_ERROR("Invalid box bounding volume definition");
        }
    }
    else if (
        const auto& sphere_node = hrz::json::get_member_or_null(volume_node, "sphere");
        sphere_node.IsArray())
    {
        if (std::array<double, 4> values{}; json::copy_array_values_fixed(values, sphere_node))
        {
            BoundingVolume::Sphere sphere;
            sphere.center = {values[0], values[1], values[2]};
            sphere.radius = values[3];
            volume.volume = sphere;
        }
        else
        {
            HRZ_LOG_ERROR("Invalid sphere bounding volume definition");
        }
    }
    else
    {
        HRZ_LOG_WARNING("No known bounding volume type found");
    }

    hrz::three_d_tiles::optimize(volume);

    return volume;
}

struct TileCounts
{
    size_t tile_count = 0;
    size_t viewer_bounding_volume_count = 0;
};

// Counts the tile and its descendants, and their viewer request volumes.
void count_tiles(const rapidjson::Value& tile_node, TileCounts& counts)
{
    counts.tile_count += 1;

    if (tile_node.HasMember("viewerRequestVolume"))
    {
        counts.viewer_bounding_volume_count += 1;
    }

    if (tile_node.HasMember("children") && tile_node["children"].IsArray())
    {
        for (const auto& child_node : tile_node["children"].GetArray())
        {
            count_tiles(child_node, counts);
        }
    }
}

hrz::three_d_tiles::ThreeDTilesTilesetDescriptor::Content parse_content(
    const rapidjson::Value& content_node,
    const hrz::three_d_tiles::ThreeDTilesTilesetDescriptor::Tile& tile,
    hrz::function_ref<BoundingVolume(const BoundingVolume&)> transform_bounding_volume)
{
    hrz::three_d_tiles::ThreeDTilesTilesetDescriptor::Content content;

    content.bounding_volume = tile.bounding_volume;

    if (const auto& bounding_volume_node = json::get_member_or_null(content_node, "boundingVolume");
        !bounding_volume_node.IsNull())
    {
        const auto content_local_bounding_volume = parse_bounding_volume(bounding_volume_node);
        const auto content_world_bounding_volume =
            transform_bounding_volume(content_local_bounding_volume);
        content.bounding_volume = content_world_bounding_volume;
    }

    content.horizon_occlusion_point =
        hrz::three_d_tiles::compute_horizon_occlusion_point(content.bounding_volume);

    if (const auto& uri_node = json::get_member_or_null(content_node, "uri"); !uri_node.IsNull())
    {
        if (uri_node.IsString())
        {
            content.uri = uri_node.GetString();
        }

        const auto& range_request = get_extension_or_null(content_node, Ext_SIRADEL_range_request);
        if (!range_request.IsNull())
        {
            auto mime_type_opt = hrz::json::get_str(range_request, "mimeType");
            // @Todo(C++23) Use monadic operations
            std::optional mime_type = mime_type_opt.has_value()
                ? std::optional{std::string(mime_type_opt.value())}
                : std::nullopt;

            content.range.emplace(
                hrz::json::get_uint64_or(range_request, "offset", 0),
                hrz::json::get_uint64_or(range_request, "length", 0), std::move(mime_type));
        }
    }

    return content;
}

void parse_contents(
    const rapidjson::Value& tile_node,
    const hrz::three_d_tiles::ThreeDTilesTilesetDescriptor& tileset,
    hrz::three_d_tiles::ThreeDTilesTilesetDescriptor::Tile& tile,
    hrz::function_ref<BoundingVolume(const BoundingVolume&)> transform_bounding_volume)
{
    const auto parse_single_content_fn = [&](const rapidjson::Value& content_node)
    { tile.contents.push_back(parse_content(content_node, tile, transform_bounding_volume)); };

    const auto parse_array_fn = [&](const rapidjson::Value& array_node)
    {
        if (!tileset.allow_multiple_contents)
        {
            HRZ_LOG_ERROR("Multiple contents found but not allowed by tileset");
            return;
        }

        for (const auto& content_node : array_node.GetArray())
        {
            parse_single_content_fn(content_node);
        }
    };

    // We are faily lenient here and accept both "content" and "contents" nodes,
    // even outside the extension object for the 1.0 case as long as multile
    // contents are allowed. It does't cost much and simplified the implementation.

    const auto parse_content_or_contents_fn = [&](const rapidjson::Value& node)
    {
        if (const auto& content_node = json::get_member_or_null(node, "content");
            !content_node.IsNull())
        {
            // Normally "content" (singular) nodes only allow a single content, but
            // some tilesets use an array instead. Doesn't cost much to be flexible here.
            if (content_node.IsArray())
            {
                parse_array_fn(content_node);
            }
            else
            {
                parse_single_content_fn(content_node);
            }
        }
        else if (
            const auto& contents_node = json::get_member_or_null(node, "contents");
            contents_node.IsArray())
        {
            parse_array_fn(contents_node);
        }
    };

    if (const auto& extension_node =
            get_extension_or_null(tile_node, Ext_3DTILES_multiple_contents);
        !extension_node.IsNull())
    {
        parse_content_or_contents_fn(extension_node);
    }
    else
    {
        parse_content_or_contents_fn(tile_node);
    }
}

unsigned int parse_tile(
    const rapidjson::Value& tile_node,
    unsigned int parent_index,
    unsigned int depth,
    hrz::three_d_tiles::RefinementType parent_refinement_type,
    const lm::dmat4& parent_world_transform,
    const lm::dmat4& root_transform,
    hrz::three_d_tiles::ThreeDTilesTilesetDescriptor& tileset)
{
    const unsigned int tile_index = tileset.tiles.size();
    tileset.tiles.push_back({});
    auto& tile = tileset.tiles.back();

    tile.parent_index = parent_index;
    tile.depth = depth;

    const auto local_transform = parse_transform(json::get_member_or_null(tile_node, "transform"));
    const auto world_transform = parent_world_transform * local_transform;
    tile.transform = world_transform;

    BoundingVolume local_bounding_volume{};
    if (const auto& bounding_volume_node = json::get_member_or_null(tile_node, "boundingVolume");
        !bounding_volume_node.IsNull())
    {
        local_bounding_volume = parse_bounding_volume(bounding_volume_node);
    }
    else
    {
        HRZ_LOG_ERROR("No bounding volume for node");
    }
    const auto world_bounding_volume =
        transform_bounding_volume(local_bounding_volume, world_transform, root_transform);
    tile.bounding_volume = world_bounding_volume;
    tile.horizon_occlusion_point =
        hrz::three_d_tiles::compute_horizon_occlusion_point(tile.bounding_volume);

    if (const auto& viewer_request_volume_node =
            json::get_member_or_null(tile_node, "viewerRequestVolume");
        !viewer_request_volume_node.IsNull())
    {
        const auto viewer_local_bounding_volume = parse_bounding_volume(viewer_request_volume_node);
        const auto viewer_world_bounding_volume = transform_bounding_volume(
            viewer_local_bounding_volume, world_transform, root_transform);
        tile.viewer_bounding_volume_index = tileset.viewer_bounding_volumes.size();
        tileset.viewer_bounding_volumes.push_back(viewer_world_bounding_volume);
    }

    tile.geometric_error = hrz::json::get_double_or(tile_node, "geometricError", 0);

    // "The transform property scales the geometricError by the largest scaling factor from the
    // matrix."
    {
        const lm::dvec3 scales{
            lm::length(world_transform.x.xyz), lm::length(world_transform.y.xyz),
            lm::length(world_transform.z.xyz)
        };
        tile.geometric_error *= lm::maxelem(scales);
    }

    static constexpr json::EnumVariant<hrz::three_d_tiles::RefinementType>
        kRefinementTypeVariants[] = {
            {"ADD", hrz::three_d_tiles::RefinementType::ADD},
            {"REPLACE", hrz::three_d_tiles::RefinementType::REPLACE},
        };

    const auto refinement_type = json::get_str_enum_or<hrz::three_d_tiles::RefinementType>(
        tile_node, "refine", kRefinementTypeVariants, parent_refinement_type);
    tile.refinement_type = refinement_type;

    parse_contents(
        tile_node, tileset, tile,
        [world_transform, root_transform](const BoundingVolume& local_volume)
        { return transform_bounding_volume(local_volume, world_transform, root_transform); });

    if (const auto& children_array = json::get_member_or_null(tile_node, "children");
        children_array.IsArray())
    {
        std::vector<unsigned int> child_indices;

        for (const auto& child_node : children_array.GetArray())
        {
            child_indices.push_back(parse_tile(
                child_node, tile_index, depth + 1, refinement_type, world_transform, root_transform,
                tileset));
        }

        // The existing reference may have been invalidated when
        // the child tiles have been added to the list, so we have
        // to make a new reference.
        auto& tile = tileset.tiles.at(tile_index);

        tile.child_count = child_indices.size();
        tile.first_child_link_index = tileset.child_links.size();

        for (const auto child_index : child_indices)
        {
            tileset.child_links.push_back(child_index);
        }
    }

    return tile_index;
}

} // namespace

namespace hrz_jobs::decode_three_d_tiles_tileset
{

hrz_jobs::JobResult run(
    const hrz_jobs::EncodedThreeDTilesTileset& params,
    hrz::three_d_tiles::ThreeDTilesTilesetDescriptor& response,
    const JobContext&)
{
    HRZ_SCOPED_SAMPLE("decode 3D tiles tileset");

    const lm::dmat4& root_transform = params.transform;
    const uint32_t root_depth = params.root_depth;

    rapidjson::Document document;
    {
        HRZ_SCOPED_SAMPLE("parse json");
        const auto json_data = params.raw_json.get_data();
        document.Parse((const char*)json_data.data(), json_data.size());

        if (const auto properties = check_json_document(document); properties.has_value())
        {
            response.gltf_up_axis = properties->gltf_up_axis;
            response.allow_gltf_content = properties->version >= kVersion_1_1;
            response.allow_multiple_contents = properties->version >= kVersion_1_1;
        }
        else
        {
            return hrz_jobs::JobResult::FAILURE;
        }
    }

    response.geometric_error = hrz::json::get_double_or(document, "geometricError", 0);

    const auto& required_ext_json = hrz::json::get_member_or_null(document, "extensionsRequired");
    if (required_ext_json.IsArray())
    {
        for (const auto& ext_json : required_ext_json.GetArray())
        {
            if (!ext_json.IsString()) continue;

            const auto ext_name = json::as_str(ext_json);
            if (ext_name == kSupportedExtensions[Ext_3DTILES_content_gltf])
            {
                response.allow_gltf_content = true;
            }
            if (ext_name == kSupportedExtensions[Ext_3DTILES_multiple_contents])
            {
                response.allow_multiple_contents = true;
            }
            else if (!std::any_of(
                         std::begin(kSupportedExtensions), std::end(kSupportedExtensions),
                         [&](const char* supported_ext) { return ext_name == supported_ext; }))
            {
                HRZ_LOG_ERROR(
                    "Unsupported 3D Tiles extension {} required", ext_name.value_or("<unknown>"));
                return hrz_jobs::JobResult::FAILURE;
            }
        }
    }

    const auto& root = json::get_member_or_null(document, "root");
    if (root.IsNull())
    {
        HRZ_LOG_ERROR("No root node in tileset");
        return hrz_jobs::JobResult::FAILURE;
    }

    TileCounts counts;
    count_tiles(root, counts);
    response.tiles.reserve(counts.tile_count);
    response.child_links.reserve(counts.tile_count - 1);
    response.viewer_bounding_volumes.reserve(counts.viewer_bounding_volume_count);

    response.root_tile_index = parse_tile(
        root, 0, root_depth, hrz::three_d_tiles::RefinementType::REPLACE, root_transform,
        root_transform, response);

    return hrz_jobs::JobResult::SUCCESS;
}

} // namespace hrz_jobs::decode_three_d_tiles_tileset
