// SPDX-FileCopyrightText: Copyright 2020 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/common/profiling.h"
#include "hrz/common/three_d_tiles.h"
#include "hrz/core/jobs/context.h"
#include "hrz/core/jobs/job_result.h"
#include "hrz/core/jobs/three_d_tiles_jobs_params.h"
#include "hrz/fnd/char_utils.h"
#include "hrz/fnd/json_utils.h"
#include "hrz/fnd/log.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <limits>
#include <optional>

static constexpr const char* SIRADEL_range_request = "SIRADEL_range_request";

namespace
{

using hrz::three_d_tiles::BoundingVolume;
using hrz::three_d_tiles::GltfUpAxis;

// Returns nullopt if the document isn't a supported tileset.
// Returns the gltfUpAxis if it is.
std::optional<GltfUpAxis> check_json_document(const rapidjson::Document& document)
{
    if (document.HasParseError())
    {
        HRZ_LOG_ERROR(
            "Could not parse 3D Tiles tileset JSON: {}",
            rapidjson::GetParseError_En(document.GetParseError()));
        return std::nullopt;
    }

    if (!document.IsObject() || !document.HasMember("asset"))
    {
        HRZ_LOG_ERROR("Invalid 3D Tiles tileset JSON");
        return std::nullopt;
    }

    const auto& asset_node = document["asset"];

    if (!asset_node.HasMember("version") || !asset_node["version"].IsString())
    {
        HRZ_LOG_ERROR("No 3D Tiles tileset version field");
        return std::nullopt;
    }

    const auto version = asset_node["version"].GetString();
    if (std::strcmp(version, "1.0") != 0)
    {
        HRZ_LOG_ERROR(
            "Unsupported 3D Tiles tileset version: Expected \"1.0\", got \"{}\"", version);
        return std::nullopt;
    }

    GltfUpAxis gltf_up_axis = GltfUpAxis::Y;
    if (asset_node.HasMember("gltfUpAxis"))
    {
        const auto& gltf_up_axis_node = asset_node["gltfUpAxis"];
        if (gltf_up_axis_node.IsString() && gltf_up_axis_node.GetStringLength() == 1)
        {
            char gltf_up_axis_char = hrz::ascii_to_lower(gltf_up_axis_node.GetString()[0]);
            if (gltf_up_axis_char == 'x')
            {
                gltf_up_axis = GltfUpAxis::X;
            }
            else if (gltf_up_axis_char == 'z')
            {
                gltf_up_axis = GltfUpAxis::Z;
            }
        }
    }

    return {gltf_up_axis};
}

lm::dmat4 parse_transform(const rapidjson::Value& transform_node)
{
    if (!transform_node.IsArray())
    {
        HRZ_LOG_ERROR("Invalid transform definition");
        return lm::dmat4::identity();
    }

    const auto& array = transform_node.GetArray();

    if (array.Size() != 16)
    {
        HRZ_LOG_ERROR("Invalid transform definition");
        return lm::dmat4::identity();
    }

    lm::dmat4 transform;

    for (unsigned int i = 0; i < 16; ++i)
    {
        const auto& entry = array[i];
        if (!entry.IsNumber())
        {
            HRZ_LOG_ERROR("Invalid transform definition");
            return lm::dmat4::identity();
        }

        transform.e[i] = entry.GetDouble();
    }

    return transform;
}

BoundingVolume parse_bounding_volume(const rapidjson::Value& volume_node)
{
    BoundingVolume volume;
    std::array<double, 12> values;

    auto read_values = [&](const char* node_name, unsigned int expected_value_count)
    {
        if (!volume_node[node_name].IsArray())
        {
            HRZ_LOG_ERROR("Invalid bounding {} definition", node_name);
            return false;
        }

        const auto& array = volume_node[node_name].GetArray();

        if (array.Size() > expected_value_count)
        {
            HRZ_LOG_ERROR("Invalid bounding {} definition", node_name);
            return false;
        }

        for (unsigned int i = 0; i < array.Size() && i < expected_value_count; ++i)
        {
            const auto& value = array[i];

            if (!value.IsNumber())
            {
                HRZ_LOG_ERROR("Invalid bounding {} definition", node_name);
                return false;
            }

            values[i] = value.GetDouble();
        }

        return true;
    };

    if (volume_node.HasMember("region"))
    {
        if (read_values("region", 6))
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
    }
    else if (volume_node.HasMember("box"))
    {
        if (read_values("box", 12))
        {
#define NORMALIZE_BOX_AXIS(x)                                \
    do                                                       \
    {                                                        \
        double length = lm::length(half_##x##_axis);         \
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
            lm::dvec3 half_u_axis = {values[3], values[4], values[5]};
            lm::dvec3 half_v_axis = {values[6], values[7], values[8]};
            lm::dvec3 half_w_axis = {values[9], values[10], values[11]};
            NORMALIZE_BOX_AXIS(u);
            NORMALIZE_BOX_AXIS(v);
            NORMALIZE_BOX_AXIS(w);
            volume.volume = box;

#undef NORMALIZE_BOX_AXIS
        }
    }
    else if (volume_node.HasMember("sphere"))
    {
        if (read_values("sphere", 4))
        {
            BoundingVolume::Sphere sphere;
            sphere.center = {values[0], values[1], values[2]};
            sphere.radius = values[3];
            volume.volume = sphere;
        }
    }
    else
    {
        HRZ_LOG_WARNING("No known bounding volume type found");
    }

    hrz::three_d_tiles::optimize(volume);

    return volume;
}

hrz::three_d_tiles::RefinementType parse_refinement_type(const rapidjson::Value& refinement_node)
{
    const auto str = refinement_node.GetString();

    if (std::strcmp(str, "ADD") == 0)
    {
        return hrz::three_d_tiles::RefinementType::ADD;
    }
    else if (std::strcmp(str, "REPLACE") == 0)
    {
        return hrz::three_d_tiles::RefinementType::REPLACE;
    }

    HRZ_LOG_WARNING("Invalid refinement type: {}", str);

    return hrz::three_d_tiles::RefinementType::REPLACE;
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

unsigned int parse_tile(
    const rapidjson::Value& tile_node,
    unsigned int parent_index,
    unsigned int depth,
    hrz::three_d_tiles::RefinementType parent_refinement_type,
    const lm::dmat4& parent_world_transform,
    const lm::dmat4& root_transform,
    hrz::three_d_tiles::ThreeDTilesTilesetDescriptor& response)
{
    unsigned int tile_index = response.tiles.size();
    response.tiles.push_back({});
    auto& tile = response.tiles.back();

    tile.parent_index = parent_index;
    tile.depth = depth;

    auto local_transform = tile_node.HasMember("transform")
        ? parse_transform(tile_node["transform"])
        : lm::dmat4::identity();
    auto world_transform = parent_world_transform * local_transform;
    tile.transform = world_transform;

    BoundingVolume local_bounding_volume;
    if (tile_node.HasMember("boundingVolume"))
    {
        local_bounding_volume = parse_bounding_volume(tile_node["boundingVolume"]);
    }
    else
    {
        HRZ_LOG_ERROR("No bounding volume for node");
    }
    auto world_bounding_volume =
        transform_bounding_volume(local_bounding_volume, world_transform, root_transform);
    tile.bounding_volume = world_bounding_volume;

    if (tile_node.HasMember("viewerRequestVolume"))
    {
        auto viewer_local_bounding_volume = parse_bounding_volume(tile_node["viewerRequestVolume"]);
        auto viewer_world_bounding_volume = transform_bounding_volume(
            viewer_local_bounding_volume, world_transform, root_transform);
        tile.viewer_bounding_volume_index = response.viewer_bounding_volumes.size();
        response.viewer_bounding_volumes.push_back(viewer_world_bounding_volume);
    }

    tile.geometric_error = hrz::json::get_double_or(tile_node, "geometricError", 0);

    // "The transform property scales the geometricError by the largest scaling factor from the
    // matrix."
    {
        lm::dvec3 scales{
            lm::length(world_transform.x.xyz), lm::length(world_transform.y.xyz),
            lm::length(world_transform.z.xyz)
        };
        tile.geometric_error *= lm::maxelem(scales);
    }

    auto refinement_type = parent_refinement_type;
    if (tile_node.HasMember("refine"))
    {
        refinement_type = parse_refinement_type(tile_node["refine"]);
    }
    tile.refinement_type = refinement_type;

    std::optional<BoundingVolume> content_bounding_volume;

    if (tile_node.HasMember("content"))
    {
        const auto& content_node = tile_node["content"];

        if (content_node.HasMember("boundingVolume"))
        {
            auto content_local_bounding_volume =
                parse_bounding_volume(content_node["boundingVolume"]);
            auto content_world_bounding_volume = transform_bounding_volume(
                content_local_bounding_volume, world_transform, root_transform);
            content_bounding_volume = content_world_bounding_volume;
        }

        if (content_node.HasMember("uri"))
        {
            if (const auto& uri_node = content_node["uri"]; uri_node.IsString())
            {
                tile.uri = uri_node.GetString();
            }

            const auto& range_request = hrz::json::get_nested_member_or_null(
                content_node, {"extensions", SIRADEL_range_request});
            if (!range_request.IsNull())
            {
                tile.range.emplace(
                    hrz::json::get_uint64_or(range_request, "offset", 0),
                    hrz::json::get_uint64_or(range_request, "length", 0),
                    hrz::json::get_str(range_request, "mimeType"));
            }
        }
    }

    tile.horizon_occlusion_point = hrz::three_d_tiles::compute_horizon_occlusion_point(
        content_bounding_volume.value_or(tile.bounding_volume));

    if (tile_node.HasMember("children"))
    {
        std::vector<unsigned int> child_indices;

        const auto& children_array = tile_node["children"].GetArray();

        for (const auto& child_node : children_array)
        {
            child_indices.push_back(parse_tile(
                child_node, tile_index, depth + 1, refinement_type, world_transform, root_transform,
                response));
        }

        // The existing reference may have been invalidated when
        // the child tiles have been added to the list, so we have
        // to make a new reference.
        auto& tile = response.tiles.at(tile_index);

        tile.child_count = child_indices.size();
        tile.first_child_link_index = response.child_links.size();

        for (unsigned int child_index : child_indices)
        {
            response.child_links.push_back(child_index);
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
        auto json_data = params.raw_json.get_data();
        document.Parse((const char*)json_data.data(), json_data.size());

        if (auto gltf_up_axis = check_json_document(document); gltf_up_axis.has_value())
        {
            response.gltf_up_axis = gltf_up_axis.value();
        }
        else
        {
            return hrz_jobs::JobResult::FAILURE;
        }
    }

    response.geometric_error = hrz::json::get_double_or(document, "geometricError", 0);

    if (!document.HasMember("root"))
    {
        HRZ_LOG_ERROR("No root node in tileset");
        return hrz_jobs::JobResult::FAILURE;
    }

    const auto& root = document["root"];

    TileCounts counts;
    count_tiles(root, counts);
    response.tiles.reserve(counts.tile_count);
    response.child_links.reserve(counts.tile_count - 1);
    response.viewer_bounding_volumes.reserve(counts.viewer_bounding_volume_count);

    response.root_tile_index = parse_tile(
        root, 0, root_depth, hrz::three_d_tiles::RefinementType::REPLACE, root_transform,
        root_transform, response);

    response.allow_gltf_content = false;

    const auto& required_ext_json = hrz::json::get_member_or_null(document, "extensionsRequired");
    if (required_ext_json.IsArray())
    {
        for (const auto& ext_json : required_ext_json.GetArray())
        {
            if (!ext_json.IsString()) continue;

            const auto& ext_name = ext_json.GetString();
            if (std::strcmp(ext_name, "3DTILES_content_gltf") == 0)
            {
                response.allow_gltf_content = true;
            }
            else if (std::strcmp(ext_name, "3DTILES_batch_table_hierarchy") == 0)
            {
                // Noop
            }
            else if (std::strcmp(ext_name, SIRADEL_range_request) == 0)
            {
                // Noop
            }
            else
            {
                HRZ_LOG_ERROR("Unsupported 3D Tiles extension {} required", ext_name);
                return hrz_jobs::JobResult::FAILURE;
            }
        }
    }

    return hrz_jobs::JobResult::SUCCESS;
}

} // namespace hrz_jobs::decode_three_d_tiles_tileset
