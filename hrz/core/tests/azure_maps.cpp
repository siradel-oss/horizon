// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/core/planet/azure_maps.h"

#include <gtest/gtest.h>

#include <cstring>

namespace
{

namespace az = hrz::planet::azure_maps;

std::span<const std::byte> as_bytes(const char* str)
{
    return {(const std::byte*)str, std::strlen(str)};
}

TEST(AzureMaps, request_params_default_endpoint)
{
    auto params =
        az::normalize_request_params({.api_key = "key", .tileset_id = "microsoft.imagery"});
    EXPECT_EQ("https://atlas.microsoft.com", params.endpoint);

    params = az::normalize_request_params(
        {.endpoint = "https://eu.atlas.microsoft.com//", .tileset_id = "a"});
    EXPECT_EQ("https://eu.atlas.microsoft.com", params.endpoint);
}

TEST(AzureMaps, tileset_url)
{
    auto params = az::normalize_request_params(
        {.api_key = "my key",
         .tileset_id = "microsoft.imagery",
         .language = "fr-FR",
         .view = "Auto"});
    EXPECT_EQ(
        "https://atlas.microsoft.com/map/tileset?api-version=2024-04-01"
        "&tilesetId=microsoft.imagery&subscription-key=my%20key",
        az::make_tileset_url(params));
}

TEST(AzureMaps, tile_url_without_optional_parameters)
{
    auto params = az::normalize_request_params({.tileset_id = "microsoft.base.road"});
    EXPECT_EQ(
        "https://atlas.microsoft.com/map/tile?api-version=2024-04-01"
        "&tilesetId=microsoft.base.road&zoom=6&x=10&y=22&tileSize=256",
        az::make_tile_url(params, {10, 22, 6}));
}

TEST(AzureMaps, tile_url_with_optional_parameters)
{
    auto params = az::normalize_request_params(
        {.api_key = "abc",
         .tileset_id = "microsoft.base.road",
         .language = "fr-FR",
         .view = "Auto"});
    EXPECT_EQ(
        "https://atlas.microsoft.com/map/tile?api-version=2024-04-01"
        "&tilesetId=microsoft.base.road&zoom=6&x=10&y=22&tileSize=256"
        "&language=fr-FR&view=Auto&subscription-key=abc",
        az::make_tile_url(params, {10, 22, 6}));
}

TEST(AzureMaps, attribution_cell)
{
    auto cell = az::get_attribution_cell({5, 9, 4});
    EXPECT_EQ(hrz::TileCoords(0, 1, 1), cell.area);
    EXPECT_EQ(4, cell.zoom);

    cell = az::get_attribution_cell({1, 0, 1});
    EXPECT_EQ(hrz::TileCoords(0, 0, 0), cell.area);
    EXPECT_EQ(1, cell.zoom);

    EXPECT_EQ(az::get_attribution_cell({80, 40, 10}), az::get_attribution_cell({87, 47, 10}));
    EXPECT_NE(az::get_attribution_cell({80, 40, 10}), az::get_attribution_cell({88, 40, 10}));
}

TEST(AzureMaps, attribution_url)
{
    auto params =
        az::normalize_request_params({.api_key = "abc", .tileset_id = "microsoft.imagery"});
    EXPECT_EQ(
        "https://atlas.microsoft.com/map/attribution?api-version=2024-04-01"
        "&tilesetId=microsoft.imagery&zoom=2"
        "&bounds=-180.000000,-85.051129,180.000000,85.051129&subscription-key=abc",
        az::make_attribution_url(params, az::get_attribution_cell({1, 2, 2})));
}

TEST(AzureMaps, parse_attribution_response)
{
    auto copyrights = az::parse_attribution_response(as_bytes(
        R"({"copyrights": ["<a data-azure-maps-attribution-tileset=\"microsoft.base\">&copy;2022 TomTom</a>", "", 3]})"));
    ASSERT_TRUE(copyrights.has_value());
    ASSERT_EQ(1, copyrights->size());
    EXPECT_EQ(
        R"(<a data-azure-maps-attribution-tileset="microsoft.base">&copy;2022 TomTom</a>)",
        copyrights->at(0));

    EXPECT_FALSE(az::parse_attribution_response(as_bytes("{")).has_value());
    EXPECT_FALSE(az::parse_attribution_response(as_bytes(R"({"error": {}})")).has_value());
}

} // namespace
