// SPDX-FileCopyrightText: Copyright 2022 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "hrz/core/data_texture.h"
#include "hrz/core/model/common.h"
#include "hrz/core/model/descriptor.h"
#include "hrz/core/model/model.h"
#include "hrz/core/model/renderable.h"
#include "hrz/core/model/ubo_defs.h"
#include "hrz/core/selection_storage.h"
#include "hrz/fnd/function_ref.h"

namespace hrz::model
{

struct ModelPrototype;

class ModelGeometry
{
public:
    enum class Status
    {
        Loading,
        Ready,
        Error,
    };

    struct Primitive
    {
        // Addresses ModelGeometry::_streams
        size_t first_stream = 0;
        size_t stream_count = 0;

        lm::dbbox3 bbox;
        int node_instance_id;

        my::DrawBatchInfo batch;
        my::ResourceHandle index_buffer;
        VertexCompressionParamsUniformData position_compression;
        VertexCompressionParamsUniformData normal_compression;
    };

private:
    UsedResources<int> _used_vertex_buffers;
    UsedResources<int> _used_index_buffers;
    UsedResources<int> _used_draco_meshes;

    enum InternalStatus
    {
        Uninitialized,
        Initialized,
        Built,
        Error,
    };

    InternalStatus _status;

    std::vector<Primitive> _primitives;
    std::vector<my::VertexInputStream> _streams;
    bool _has_normals;

    uint32_t _object_id_offset{};
    picking::ObjectReference _object_reference;
    picking::FeatureReference _feature_reference;

    bool ready_to_build() const;

    // Returns true if successful
    bool build_primitive(
        ModelPrototype* proto,
        SharedResources* sr,
        const ModelDescriptor::MeshInstance& desc_mesh,
        const ModelDescriptor::Primitive& desc_prim);

protected:
    virtual void initialize(ModelPrototype*, std::span<const char* const> additional_streams = {});

    virtual void build(ModelPrototype*, SharedResources*, Render*);

    void set_status_to_error() { _status = InternalStatus::Error; }

public:
    ModelGeometry(
        uint32_t object_id_offset,
        const picking::ObjectReference& object_reference,
        const picking::FeatureReference& feature_reference);
    virtual ~ModelGeometry() = default;

    virtual void destroy(ModelPrototype*);

    Status status() const;

    void work(ModelPrototype*);
    RenderRequest work_gpu(ModelPrototype*, SharedResources*, Render*);

    Primitive& get_primitive(size_t i) { return _primitives[i]; }

    std::span<const my::VertexInputStream> get_streams(const Primitive&);
    BSphere<double> compute_bsphere(const lm::dmat4& transform) const;

    void fill_ubo_data(MeshGeometryUniformData*);

    virtual void callback_additional_streams(
        SharedResources*,
        const hrz::function_ref<void(const AdditionalVertexInputStream&)>& callback);

    // Called when a new stream is added to the geometry. This can be used to track
    // additional properties of the stream, and can also modify stream properties
    // once they are found and before they are added to the geometry.
    virtual my::VertexInputStream on_before_add_stream(
        size_t /* primitive_index */,
        const my::VertexInputStream& stream)
    {
        return stream;
    }
};

class BatchedModelGeometry : public ModelGeometry
{
    using FeatureIdsTextureResource =
        DataTexture<HRZ_S_B3DM_DATA_TEXTURE_WIDTH, my::TextureFormat::RG32UI, uint64_t>;
    using FeatureColorsTextureResource =
        DataTexture<HRZ_S_B3DM_DATA_TEXTURE_WIDTH, my::TextureFormat::SRGBA8, lm::ubvec4>;

    // When there are no feature ids, the feature ids and selection textures
    // are not created, and shared fallback textures are used instead.
    std::optional<FeatureIdsTextureResource> _feature_ids_texture;
    std::optional<selection::SelectionStorageUint32TextureMultiIndex> _selection_storage;

    FeatureColorsTextureResource _colors_texture;
    bool _has_transparent_feature_colors = false;

    void initialize(ModelPrototype*, std::span<const char* const> additional_streams = {}) override;
    void build(ModelPrototype*, SharedResources*, Render*) override;

public:
    BatchedModelGeometry(
        ModelPrototype* proto,
        uint32_t object_id_offset,
        const picking::ObjectReference& object_reference,
        const picking::FeatureReference& feature_reference,
        size_t batch_length,
        std::span<const vector_data::FeatureIdHash> feature_id_hashes);

    void destroy(ModelPrototype*) override;

    void callback_additional_streams(
        SharedResources*,
        const hrz::function_ref<void(const AdditionalVertexInputStream&)>& callback) override;

    my::VertexInputStream on_before_add_stream(
        size_t primitive_index,
        const my::VertexInputStream& stream) override;

    void set_selection(const hrz::flat_hash_set<vector_data::FeatureIdHash>& selected_objects);
    void set_colors(std::span<const lm::ubvec4>);

    void update_gpu_data(Render*);

    void patch_render_data(Render*, SharedResources* sr, RenderablePrimitive::MeshRenderData*);
};

} // namespace hrz::model
