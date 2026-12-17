// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/common/fmt.h" // IWYU pragma: keep
#include "hrz/common/geo.h"
#include "hrz/common/proj.h"
#include "hrz/core/base_url.h"
#include "hrz/core/planet/azure_maps.h"
#include "hrz/core/planet/raster_provider.h"
#include "hrz/core/planet/tile_fetcher.h"
#include "hrz/core/tile_url_generator.h"
#include "hrz/core/tilejson.h"
#include "hrz/fnd/json_utils.h"
#include "hrz/fnd/string_utils.h"
#include "hrz/fnd/url_utils.h"

#include <fmt/format.h>
#include <rapidjson/document.h>

#include <algorithm>
#include <cassert>
#include <optional>
#include <string_view>

// See https://learn.microsoft.com/en-us/rest/api/maps/render

namespace hrz::planet::azure_maps
{
namespace
{

void append_query_parameter(std::string& url, std::string_view name, std::string_view value)
{
    if (value.empty()) return;

    url += '&';
    url += name;
    url += '=';
    url += hrz::url::percent_encode(value);
}

std::string make_base_url(const RequestParams& params, std::string_view path)
{
    std::string url = fmt::format(
        "{}{}?api-version={}&tilesetId={}", params.endpoint, path, kApiVersion,
        hrz::url::percent_encode(params.tileset_id));
    return url;
}

} // namespace

RequestParams normalize_request_params(RequestParams params)
{
    if (params.endpoint.empty()) params.endpoint = kDefaultEndpoint;
    params.endpoint.resize(str::rtrim_s(params.endpoint, '/').size());
    return params;
}

std::string make_tileset_url(const RequestParams& params)
{
    std::string url = make_base_url(params, "/map/tileset");
    append_query_parameter(url, "subscription-key", params.api_key);
    return url;
}

std::string make_tile_url(const RequestParams& params, TileCoords tile)
{
    std::string url = make_base_url(params, "/map/tile");
    url += fmt::format("&zoom={}&x={}&y={}&tileSize=256", tile.lod, tile.x, tile.y);
    append_query_parameter(url, "language", params.language);
    append_query_parameter(url, "view", params.view);
    append_query_parameter(url, "subscription-key", params.api_key);
    return url;
}

AttributionCell get_attribution_cell(TileCoords tile)
{
    AttributionCell cell{tile, tile.lod};
    for (uint8_t i = 0; i < kAttributionCellLevelOffset && cell.area.lod > 0; ++i)
    {
        cell.area = cell.area.parent();
    }
    return cell;
}

std::string make_attribution_url(const RequestParams& params, const AttributionCell& cell)
{
    const GeoBounds bounds = mercator_tile_bounds(cell.area);

    std::string url = make_base_url(params, "/map/attribution");
    url += fmt::format(
        "&zoom={}&bounds={:.6f},{:.6f},{:.6f},{:.6f}", cell.zoom, lm::degrees(bounds.west),
        lm::degrees(bounds.south), lm::degrees(bounds.east), lm::degrees(bounds.north));
    append_query_parameter(url, "subscription-key", params.api_key);
    return url;
}

std::optional<std::vector<std::string>> parse_attribution_response(
    std::span<const std::byte> raw_data)
{
    rapidjson::Document doc;
    doc.Parse((const char*)raw_data.data(), raw_data.size());

    if (doc.HasParseError()) return std::nullopt;

    const auto& copyrights = json::get_member_or_null(doc, "copyrights");
    if (!copyrights.IsArray()) return std::nullopt;

    std::vector<std::string> result;
    for (const auto& copyright : copyrights.GetArray())
    {
        if (auto str = json::as_str(copyright); str.has_value() && !str->empty())
        {
            result.emplace_back(*str);
        }
    }
    return result;
}

} // namespace hrz::planet::azure_maps

namespace hrz::planet
{
namespace
{

namespace az = azure_maps;

static constexpr size_t kMaxConcurrentAttributionRequests = 4;

struct AzureMapsUrlGenerator : public TileUrlGenerator
{
    az::RequestParams params;

    explicit AzureMapsUrlGenerator(az::RequestParams params) : params(std::move(params)) {}

    std::string make_url(uint32_t x, uint32_t y, uint32_t z) override
    {
        return az::make_tile_url(params, TileCoords(x, y, (uint8_t)z));
    }
};

// Azure Maps attributions depend on the zoom level and on the displayed area. They are requested
// lazily, the first time a tile of a given area is displayed.
class AzureMapsAttributionPolicy : public TileAttributionPolicy
{
    enum class CellStatus
    {
        Pending,
        Loading,
        Done,
        Failed,
    };

    struct Cell
    {
        CellStatus status = CellStatus::Pending;
        hrz::InlinedVector<AttributionHandle, 4> attributions;
    };

    struct LoadingCell
    {
        az::AttributionCell cell;
        assets_loader::Ticket ticket;
    };

    az::RequestParams _params;
    std::string _user_attribution;
    std::string _tileset_attribution;
    AttributionHandle _user_attribution_handle;
    AttributionHandle _tileset_attribution_handle;
    bool _registered_static_attributions = false;

    mutable hrz::flat_hash_map<az::AttributionCell, Cell> _cells;
    mutable std::vector<az::AttributionCell> _pending_cells;
    std::vector<LoadingCell> _loading_cells;

public:
    AzureMapsAttributionPolicy(
        az::RequestParams params,
        std::string_view user_attribution,
        std::string_view tileset_attribution) :
        _params(std::move(params)),
        _user_attribution(user_attribution),
        _tileset_attribution(tileset_attribution)
    {
    }

    void work(AttributionRegistry* registry) override
    {
        if (!_registered_static_attributions)
        {
            _user_attribution_handle =
                attribution::register_attribution(registry, {_user_attribution, ""});
            _tileset_attribution_handle =
                attribution::register_attribution(registry, {_tileset_attribution, ""});
            _registered_static_attributions = true;
        }
    }

    hrz::InlinedVector<AttributionHandle, 4> get_tile_attribution(TileCoords tile) const override
    {
        hrz::InlinedVector<AttributionHandle, 4> result;
        if (_user_attribution_handle)
        {
            result.push_back(_user_attribution_handle);
        }

        const auto key = az::get_attribution_cell(tile);
        auto [it, inserted] = _cells.try_emplace(key);
        if (inserted)
        {
            _pending_cells.push_back(key);
        }

        const Cell& cell = it->second;
        if (cell.status == CellStatus::Done && !cell.attributions.empty())
        {
            result.insert(result.end(), cell.attributions.begin(), cell.attributions.end());
        }
        else if (_tileset_attribution_handle)
        {
            result.push_back(_tileset_attribution_handle);
        }

        return result;
    }

    void fetch_attributions(
        AssetsLoader* al,
        BlobAllocator* ba,
        AttributionRegistry* registry,
        const HttpHeaders& headers,
        assets_loader::Queue queue)
    {
        for (auto it = _loading_cells.begin(); it != _loading_cells.end();)
        {
            if (!assets_loader::is_finished(al, it->ticket))
            {
                ++it;
                continue;
            }

            Cell& cell = _cells[it->cell];
            cell.status = CellStatus::Failed;

            if (assets_loader::get_status(al, it->ticket) == assets_loader::RequestStatus::Loaded)
            {
                auto blob = assets_loader::get_blob(al, ba, it->ticket);
                if (auto copyrights = az::parse_attribution_response(blob.get_data()))
                {
                    for (const auto& copyright : *copyrights)
                    {
                        auto handle = attribution::register_attribution(registry, {copyright, ""});
                        if (handle
                            && std::find(cell.attributions.begin(), cell.attributions.end(), handle)
                                == cell.attributions.end())
                        {
                            cell.attributions.push_back(handle);
                        }
                    }
                    cell.status = CellStatus::Done;
                }
                else
                {
                    HRZ_LOG_WARNING("Couldn't parse Azure Maps attribution response");
                }
            }

            assets_loader::end(al, it->ticket);
            it = _loading_cells.erase(it);
        }

        // Most recently displayed areas first.
        while (!_pending_cells.empty() && _loading_cells.size() < kMaxConcurrentAttributionRequests)
        {
            const auto key = _pending_cells.back();
            _pending_cells.pop_back();

            _cells[key].status = CellStatus::Loading;
            _loading_cells.push_back(
                {key,
                 assets_loader::begin(
                     al, az::make_attribution_url(_params, key), headers, queue,
                     assets_loader::MAX_PRIORITY)});
        }
    }

    void cancel(AssetsLoader* al)
    {
        for (const auto& loading : _loading_cells)
        {
            assets_loader::end(al, loading.ticket);
            _cells[loading.cell].status = CellStatus::Pending;
            _pending_cells.push_back(loading.cell);
        }
        _loading_cells.clear();
    }

    bool is_working() const { return !_loading_cells.empty() || !_pending_cells.empty(); }

    size_t get_cell_count() const { return _cells.size(); }
};

} // namespace

bool is_provider_model_complete(const hrz_proto::AzureMapsRasterProviderParams& params)
{
    if (params.tileset_id().empty()) return false;

    return !params.api_key().empty() || !params.http_headers().headers().empty();
}

hrz_proto::ImageFormat get_image_format(const hrz_proto::AzureMapsRasterProviderParams&)
{
    return hrz_proto::ImageFormat::SRGBA_8;
}

class AzureMapsProvider : public RasterProvider
{
public:
    AzureMapsProvider(
        const hrz_proto::AzureMapsRasterProviderParams& params,
        assets_loader::Queue queue,
        uint32_t default_tile_cache_size,
        uint64_t raster_id) :
        _status(InternalStatus::LoadingDescriptor),
        _request_params(
            az::normalize_request_params({
                .endpoint = std::string(params.endpoint()),
                .api_key = std::string(params.api_key()),
                .tileset_id = std::string(params.tileset_id()),
                .language = std::string(params.language()),
                .view = std::string(params.view()),
            })),
        _headers(assets_loader::from_proto(params.http_headers())),
        _user_attribution(params.attribution()),
        _al_queue(queue),
        _missing_tile_policy(params.missing_tile_policy()),
        _tile_cache_capacity(
            params.override_tile_cache_size() ? params.tile_cache_size() : default_tile_cache_size),
        _descriptor_ticket(0),
        _raster_id(raster_id)
    {
    }

    hrz_proto::RasterProvider::ProviderTypeCase get_raster_provider_type() const override
    {
        return hrz_proto::RasterProvider::ProviderTypeCase::kAzureMaps;
    }

    hrz_proto::ImageFormat get_image_format() const override { return hrz_proto::SRGBA_8; }

    void set_load_queue(assets_loader::Queue queue) override { _al_queue = queue; }

    Status get_status() const override
    {
        switch (_status)
        {
            case InternalStatus::LoadingDescriptor: return Status::Loading;
            case InternalStatus::Ready: return Status::Ready;
            case InternalStatus::Error: return Status::Error;
            default: assert(false && "Unhandled case"); return Status::Error;
        }
    }

    const hrz::planet::TiledRasterGeometry& get_geometry() const override
    {
        assert(_status == InternalStatus::Ready);
        return _geometry;
    }

    const hrz_proto::RasterNodata& get_nodata() const override
    {
        return hrz_proto::RasterNodata::default_instance();
    }

    TileStatus get_tile_status(LockTicket lock_ticket) override
    {
        if (_fetcher.has_value())
        {
            return _fetcher->get_tile_status((TileFetcher::LockTicket)lock_ticket);
        }
        else
        {
            return TileStatus::Loading;
        }
    }

    TileImage get_tile_image(LockTicket lock_ticket) override
    {
        assert(_status == InternalStatus::Ready);
        return _fetcher->get_tile_image((TileFetcher::LockTicket)lock_ticket);
    }

    void cancel_jobs_and_release_tiles(AssetsLoader* al, BlobAllocator* ba, JobScheduler* js)
        override
    {
        assert(al && ba && js);

        if (_status == InternalStatus::LoadingDescriptor)
        {
            assets_loader::end(al, _descriptor_ticket);
        }
        else if (_status == InternalStatus::Ready)
        {
            _attribution_policy->cancel(al);
            _fetcher->cancel_jobs_and_release_tiles(al, ba, js);
        }
    }

    void release_tile(LockTicket lock_ticket, bool nominate_for_eviction = false) override
    {
        if (_fetcher.has_value())
        {
            _fetcher->release_tile((TileFetcher::LockTicket)lock_ticket, nominate_for_eviction);
        }
    }

    LockTicket request_and_lock_tile(TileCoords tile_coords, AssetsLoader* al, uint32_t priority)
        override
    {
        if (_status != InternalStatus::Ready) return LockTicket::Invalid;

        if (tile_coords.lod < _lod_min || tile_coords.lod > _lod_max)
        {
            HRZ_LOG_DEBUG("Tile {} is outside Azure Maps tileset zoom levels", tile_coords);
            return LockTicket::Invalid;
        }

        return (LockTicket)_fetcher->request_and_lock_tile(tile_coords, al, _al_queue, priority);
    }

    LockTicket lock_tile_if_ready(TileCoords tile_coords) override
    {
        if (_status != InternalStatus::Ready) return LockTicket::Invalid;

        return (LockTicket)_fetcher->lock_tile_if_ready(tile_coords);
    }

    void work(
        AssetsLoader* al,
        BlobAllocator* ba,
        JobScheduler* js,
        AttributionRegistry* attributions) override
    {
        assert(al && ba && js);

        if (_status == InternalStatus::LoadingDescriptor)
        {
            if (!assets_loader::is_valid(al, _descriptor_ticket))
            {
                _descriptor_ticket = assets_loader::begin(
                    al, az::make_tileset_url(_request_params), _headers, _al_queue);
            }
            else if (assets_loader::is_finished(al, _descriptor_ticket))
            {
                if (assets_loader::get_status(al, _descriptor_ticket)
                    == assets_loader::RequestStatus::Loaded)
                {
                    auto raw_data = assets_loader::get_blob(al, ba, _descriptor_ticket).get_data();
                    _status =
                        setup_provider(raw_data) ? InternalStatus::Ready : InternalStatus::Error;
                }
                else
                {
                    HRZ_LOG_ERROR(
                        "Couldn't load Azure Maps tileset \"{}\"", _request_params.tileset_id);
                    _status = InternalStatus::Error;
                }

                assets_loader::end(al, _descriptor_ticket);
            }
        }
        else if (_status == InternalStatus::Ready)
        {
            _fetcher->work(al, ba, js, attributions);
            _attribution_policy->fetch_attributions(al, ba, attributions, _headers, _al_queue);
        }
    }

    bool is_working() const override
    {
        return _status == InternalStatus::LoadingDescriptor
            || (_status == InternalStatus::Ready
                && (_fetcher->is_working() || _attribution_policy->is_working()));
    }

    UpdateAction notify_model_update(
        const scene_model::RasterProviderPath& path,
        const hrz_proto::RasterProvider& provider_model) override
    {
        if (path.leaf() || !path.is_azure_maps())
        {
            return UpdateAction::RecreateProvider;
        }

        auto provider_path = path.clone().azure_maps();
        if (provider_path.is_http_headers())
        {
            if (set_http_headers(
                    assets_loader::from_proto(provider_model.azure_maps().http_headers())))
            {
                return UpdateAction::RecreateProvider;
            }
            else
            {
                return UpdateAction::KeepTiles;
            }
        }

        return UpdateAction::RecreateProvider;
    }

    bool set_http_headers(const HttpHeaders& new_headers) override
    {
        auto old = std::exchange(_headers, new_headers);
        if (_fetcher.has_value())
        {
            _fetcher->set_http_headers(_headers);
        }
        return old.hash_content() != _headers.hash_content();
    }

    void dev_ui(mu_Context* ctx) override
    {
        fmt::memory_buffer buffer;
        fmt::format_to(
            std::back_inserter(buffer), "AzureMapsProvider [{}]", _request_params.tileset_id);
        buffer.push_back(0);

        if (mu_begin_treenode(ctx, buffer.data()))
        {
            if (_attribution_policy)
            {
                mu_label(
                    ctx,
                    fmt::format("Attribution areas: {}", _attribution_policy->get_cell_count())
                        .c_str());
            }
            if (_fetcher.has_value())
            {
                _fetcher->dev_ui(ctx);
            }
            mu_end_treenode(ctx);
        }
    }

private:
    bool setup_provider(std::span<const std::byte> raw_data)
    {
        auto tilejson_opt =
            tilejson::parse_tilejson(raw_data, BaseUrl(_request_params.endpoint, false));
        if (!tilejson_opt.has_value())
        {
            HRZ_LOG_ERROR(
                "Couldn't parse Azure Maps tileset \"{}\" descriptor", _request_params.tileset_id);
            return false;
        }

        const auto& tileset = tilejson_opt.value();

        _lod_min = tileset.min_level;
        _lod_max = tileset.max_level;

        _geometry.projection.set_descriptor_type(
            hrz_proto::SrsDescriptorType::PROJ4_STRING_DESCRIPTOR);
        _geometry.projection.set_descriptor_(hrz_proj::wmerc_proj_str);

        auto tiling = _geometry.tiling_scheme.mutable_global_tiling();
        tiling->set_tile_size(256);
        tiling->set_level_zero_tile_count_x(1);
        tiling->set_level_zero_tile_count_y(1);
        tiling->set_min_level(_lod_min);
        tiling->set_max_level(_lod_max);
        tiling->set_border_tile_aspect(hrz_proto::BorderTileAspect::FULL_SIZED);

        auto web_mercator_bounds = lm::dbbox2(
            hrz::geo_to_web_mercator(GeoPosition2{tileset.bounds.south, tileset.bounds.west}),
            hrz::geo_to_web_mercator(GeoPosition2{tileset.bounds.north, tileset.bounds.east}));
        web_mercator_bounds.min.y =
            std::max(web_mercator_bounds.min.y, -hrz::MERCATOR_MAX_LAT_METERS);
        web_mercator_bounds.max.y =
            std::min(web_mercator_bounds.max.y, hrz::MERCATOR_MAX_LAT_METERS);
        _geometry.bounds = web_mercator_bounds;

        auto attribution_policy = std::make_unique<AzureMapsAttributionPolicy>(
            _request_params, _user_attribution, tileset.attribution);
        _attribution_policy = attribution_policy.get();

        _fetcher.emplace(
            std::make_unique<UrlTileRequester>(
                std::make_unique<AzureMapsUrlGenerator>(_request_params), std::nullopt, _headers),
            _lod_min, _missing_tile_policy == hrz_proto::MissingTilePolicy::USE_LOWER_RESOLUTION,
            std::make_unique<ImageTileDecoder>(get_image_format(), _raster_id),
            std::move(attribution_policy), _tile_cache_capacity, _raster_id,
            TileFetcher::MetricInfo{
                provider_request_tally_metric_name(
                    hrz_proto::RasterProvider::ProviderTypeCase::kAzureMaps),
                _request_params.endpoint.c_str()
            });

        return true;
    }

    enum class InternalStatus
    {
        LoadingDescriptor,
        Ready,
        Error,
    };

    InternalStatus _status;
    az::RequestParams _request_params;
    HttpHeaders _headers;
    std::string _user_attribution;
    assets_loader::Queue _al_queue;
    hrz_proto::MissingTilePolicy _missing_tile_policy;
    size_t _tile_cache_capacity;

    assets_loader::Ticket _descriptor_ticket;

    uint32_t _lod_min = 0;
    uint32_t _lod_max = 0;

    // Owned by the fetcher.
    AzureMapsAttributionPolicy* _attribution_policy = nullptr;
    std::optional<TileFetcher> _fetcher;
    hrz::planet::TiledRasterGeometry _geometry;

    uint64_t _raster_id;
};

std::unique_ptr<RasterProvider> create_azure_maps_provider(
    const hrz_proto::AzureMapsRasterProviderParams& params,
    assets_loader::Queue queue,
    uint32_t default_tile_cache_size,
    uint64_t raster_id)
{
    return std::make_unique<AzureMapsProvider>(params, queue, default_tile_cache_size, raster_id);
}

} // namespace hrz::planet
