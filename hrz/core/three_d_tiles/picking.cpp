// SPDX-FileCopyrightText: Copyright 2020 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/common/picking_types.h"
#include "hrz/common/vector_data/attribute_type_api.h"
#include "hrz/core/three_d_tiles/system.h"
#include "hrz/core/three_d_tiles/tile_types.h"
#include "hrz/fnd/log.h"

#include <cassert>
#include <optional>
#include <span>

namespace hrz::three_d_tiles
{

namespace
{

struct UpdateSelectedFeaturesVisitor
{
    [[maybe_unused]]
    void operator ()(Tileset& tileset, ThreeDTile&, ContentSubtile auto& content) const
    {
        content.update_selection(tileset.config->selected_feature_ids);
    }
};

} // anonymous namespace

hrz::picking::ObjectReference ThreeDTilesSystem::make_object_reference_base(
    uint8_t system_picking_id,
    uint64_t range_base)
{
    hrz::picking::ObjectReference obj;
    obj.system_id = system_picking_id;
    obj.complementary_id = (range_base >> 32) & 0xff'ffff;
    obj.object_id = range_base & 0xffff'ffff;
    return obj;
}

uint64_t ThreeDTilesSystem::extract_global_object_id_from_object_reference(
    const hrz::picking::ObjectReference& ref)
{
    return (uint64_t{ref.complementary_id} << 32) | uint64_t{ref.object_id};
}

void ThreeDTilesSystem::add_selected_features(
    TilesetH handle,
    std::span<const hrz::vector_data::FeatureIdHash> feature_ids)
{
    auto tileset = get_tileset(handle);
    if (tileset == nullptr) return;

    auto* config = tileset->get_mutable_config();

    for (const auto feature_id : feature_ids)
    {
        // feature_id == 0 represents an empty feature ID. If the layer
        // has no feature IDs, we don't want to select and highlight the
        // whole layer.
        if (feature_id != 0)
        {
            config->selected_feature_ids.insert(feature_id);
        }
    }

    visit_tiles(handle, UpdateSelectedFeaturesVisitor{});
}

void ThreeDTilesSystem::clear_selected_features(TilesetH handle)
{
    auto tileset = get_tileset(handle);
    if (tileset == nullptr) return;

    tileset->get_mutable_config()->selected_feature_ids.clear();
    visit_tiles(handle, UpdateSelectedFeaturesVisitor{});
}

std::optional<std::pair<ObjectReferenceRangeOwner, uint32_t>> ThreeDTilesSystem::
    get_owner_of_object_reference(const picking::ObjectReference& ref) const
{
    const uint64_t global_object_id = extract_global_object_id_from_object_reference(ref);
    return _object_reference_range_allocator.get_owner(global_object_id);
}

std::optional<hrz::vector_data::FeatureId> ThreeDTilesSystem::get_feature_id(
    SubtileH subtile_handle,
    uint32_t batch_id)
{
    const auto* subtile = _subtile_pool.get_object(subtile_handle);
    if (!subtile || subtile->batches_to_feature_ids.empty())
    {
        return std::nullopt; // No feature ids
    }

    if (batch_id < subtile->batch_length)
    {
        assert(subtile->batches_to_feature_ids.size() == subtile->batch_length);
        return {subtile->batches_to_feature_ids.at(batch_id)};
    }

    return std::nullopt;
}

std::optional<ThreeDTilesSystem::AttributeValue> ThreeDTilesSystem::get_attribute_value(
    TilesetH tileset_handle,
    SubtileH subtile_handle,
    uint32_t batch_id,
    unsigned int attribute_index)
{
    auto tileset = _tilesets.get_object(tileset_handle);
    if (tileset == nullptr)
    {
        HRZ_LOG_WARNING("Unknown tileset handle: {}", tileset_handle);
        return std::nullopt;
    }

    const auto* subtile = _subtile_pool.get_object(subtile_handle);
    if (!subtile || batch_id >= subtile->batch_length)
    {
        return std::nullopt;
    }

    if (attribute_index >= tileset->config->attributes.size())
    {
        HRZ_LOG_WARNING(
            "Invalid attribute index for tileset {}: {}", tileset_handle, attribute_index);
        return std::nullopt;
    }

    if (attribute_index >= subtile->attribute_values.size())
    {
        return std::nullopt;
    }

    auto& values_opt = subtile->attribute_values.at(attribute_index);
    if (!values_opt.has_value())
    {
        return std::nullopt;
    }

    auto& values = values_opt.value();
    assert(values.values.size() == subtile->batch_length);

    const auto& attribute = tileset->config->attributes.at(attribute_index);

    const auto value = hrz::vector_data::attr_from<hrz::vector_data::ApiAttributeValue>(
        values.get_reader().as_ref(batch_id));

    return {{attribute.name, value}};
}

} // namespace hrz::three_d_tiles
