// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "hrz/common/tile_coords.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hrz::planet::azure_maps
{

static constexpr std::string_view kApiVersion = "2024-04-01";
static constexpr std::string_view kDefaultEndpoint = "https://atlas.microsoft.com";

// Attributions are requested for an ancestor of the displayed tile, this many levels above it, so
// that one request covers up to 8x8 tiles instead of one request per tile. The cost is that
// attributions may list providers of nearby, not displayed, areas.
static constexpr uint8_t kAttributionCellLevelOffset = 3;

struct RequestParams
{
    std::string endpoint;
    std::string api_key;
    std::string tileset_id;
    std::string language;
    std::string view;
};

// Endpoint: default value when empty, no trailing slash.
RequestParams normalize_request_params(RequestParams params);

std::string make_tileset_url(const RequestParams&);

std::string make_tile_url(const RequestParams&, TileCoords tile);

struct AttributionCell
{
    TileCoords area;
    uint8_t zoom = 0;

    friend constexpr bool operator ==(const AttributionCell&, const AttributionCell&) = default;

    template<typename H>
    friend H AbslHashValue(H h, const AttributionCell& c)
    {
        return H::combine(std::move(h), c.area, c.zoom);
    }
};

AttributionCell get_attribution_cell(TileCoords tile);

std::string make_attribution_url(const RequestParams&, const AttributionCell&);

std::optional<std::vector<std::string>> parse_attribution_response(
    std::span<const std::byte> raw_data);

} // namespace hrz::planet::azure_maps
