// SPDX-FileCopyrightText: Copyright 2021 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/core/jobs/decode_meshopt_buffer_view.h"
#include "hrz/core/model/resources/resource.h"
#include "hrz/core/render/context.h"
#include "hrz/fnd/log.h"

namespace hrz::model
{

static constexpr BlobLibrary::ConfigH NullCfg = {0};

template<my::BufferResource::BufferType TYPE>
std::optional<GpuBufferResource<TYPE>> GpuBufferResource<TYPE>::acquire(
    int view_id,
    BlobLibrary* bl,
    ModelDescriptor* descriptor,
    const monitoring::ResourceOwner& owner)
{
    if (view_id >= 0 && (size_t)view_id < descriptor->buffer_views.size())
    {
        const auto& view = descriptor->buffer_views[view_id];
        const auto buffer_index = view.meshopt.has_value() ? view.meshopt->buffer : view.buffer;

        if (buffer_index >= 0 && (size_t)buffer_index < descriptor->buffers.size())
        {
            const auto& buffer = descriptor->buffers[buffer_index];

            if (buffer.blob.has_value())
            {
                return GpuBufferResource<TYPE>(bl, buffer.blob.value(), view, owner);
            }
            else if (descriptor->embedded_resources.has_value())
            {
                return GpuBufferResource<TYPE>(
                    bl, descriptor->embedded_resources.value(), view, owner);
            }
        }
    }
    HRZ_LOG_ERROR("Couldn't create vertex buffer for view {}", view_id);
    return std::nullopt;
}

template<my::BufferResource::BufferType TYPE>
GpuBufferResource<TYPE>::GpuBufferResource(
    BlobLibrary* bl,
    BlobLibrary::Handle blob_handle_,
    const ModelDescriptor::BufferView& view,
    const monitoring::ResourceOwner& owner_) :
    blob_uri(bl->get_uri(blob_handle_, NullCfg)),
    blob_handle(blob_handle_),
    render_handle(my::ResourceHandle::null()),
    offset_in_source_buffer(view.byte_offset),
    length(view.byte_length),
    stride(view.meshopt.has_value() ? view.meshopt->byte_stride : view.byte_stride),
    meshopt_info(view.meshopt),
    status(ResourceStatus::Loading),
    owner(owner_)
{
    bl->acquire(blob_handle_, NullCfg);
}

template<my::BufferResource::BufferType TYPE>
void GpuBufferResource<TYPE>::work(BlobLibrary* bl, BlobAllocator*, JobScheduler* js, ImageDecoder*)
{
    if (status == ResourceStatus::Loading)
    {
        if (std::holds_alternative<std::monostate>(meshopt_state))
        {
            assert(blob_handle.has_value());

            const auto blob_status = bl->get_status(blob_handle.value(), NullCfg);
            switch (blob_status)
            {
                case BlobLibrary::Unloaded:
                {
                    assert(!"Blob shouldn't be unloaded at this point");
                    status = ResourceStatus::Error;
                    break;
                }
                case BlobLibrary::Loaded:
                {
                    if (meshopt_info.has_value())
                    {
                        auto [buffer_blob, _] = bl->get_blob(blob_handle.value(), NullCfg);
                        hrz_jobs::DecodeMeshoptBufferViewParams params{
                            .meshopt_info = meshopt_info.value(),
                            .blob = std::move(buffer_blob),
                        };
                        meshopt_state = hrz_jobs::add_job_decode_meshopt_buffer_view(
                            js, std::move(params), owner);

                        bl->release(blob_handle.value(), NullCfg);
                        blob_handle = std::nullopt;

                        // Still loading because we are processing
                        status = ResourceStatus::Loading;
                    }
                    else
                    {
                        status = ResourceStatus::Loaded;
                    }
                    break;
                }
                case BlobLibrary::Error:
                {
                    status = ResourceStatus::Error;
                    break;
                }
                default: break;
            }
        }
        else if (std::holds_alternative<hrz_jobs::DecodeMeshoptBufferViewTicket>(meshopt_state))
        {
            const auto ticket = std::get<hrz_jobs::DecodeMeshoptBufferViewTicket>(meshopt_state);
            const auto job_status = hrz_jobs::get_job_status(js, ticket);
            if (job_status == hrz::job_scheduler::JobStatus::Finished_Success)
            {
                meshopt_state = hrz_jobs::get_job_response(js, ticket);
                status = ResourceStatus::Loaded;
            }
            else if (job_status == hrz::job_scheduler::JobStatus::Finished_Failure)
            {
                HRZ_LOG_ERROR("Failed to decode meshopt buffer view");
                meshopt_state = std::monostate{};
                status = ResourceStatus::Error;
                hrz_jobs::cancel_job(js, ticket);
            }
        }
    }
}

template<my::BufferResource::BufferType TYPE>
void GpuBufferResource<TYPE>::work_gpu(BlobAllocator*, BlobLibrary* bl, Render* render)
{
    const auto upload_buffer =
        [this, bl, render](
            const hrz::blobs::BlobHandle& buffer_blob, size_t buffer_offset, size_t buffer_length)
    {
        const auto data = buffer_blob.get_data();

        if (buffer_offset + buffer_length > data.size())
        {
            HRZ_LOG_ERROR(
                "Invalid buffer upload range: offset {} + length {} exceeds blob size {}",
                buffer_offset, buffer_length, data.size());
            status = ResourceStatus::Error;
            return;
        }

        my::BufferResource buf_res(TYPE);
        buf_res.size = buffer_length;
        buf_res.usage = my::UsageHint::Static;
        buf_res.data = (const void*)(data.data() + buffer_offset);
        buf_res.allow_allocation_failure = true;

        render_handle = render->rc->alloc(
            &buf_res, owner,
            {{"blob library base URL"_ss, bl->get_base_url().base()}, {"URI"_ss, blob_uri}});

        status = render_handle.is_null() ? ResourceStatus::Error : ResourceStatus::Ready;

        if (render_handle.is_null())
        {
            HRZ_LOG_ERROR("Could not upload model buffer to the GPU");
        }
    };

    if (status == ResourceStatus::Loaded)
    {
        if (std::holds_alternative<hrz::blobs::BlobHandle>(meshopt_state))
        {
            const auto& buffer_blob = std::get<hrz::blobs::BlobHandle>(meshopt_state);
            upload_buffer(buffer_blob, 0, buffer_blob.data_size());
            meshopt_state = std::monostate{};
        }
        else if (blob_handle.has_value())
        {
            auto [buffer_blob, mime_type] = bl->get_blob(blob_handle.value(), NullCfg);
            upload_buffer(buffer_blob, offset_in_source_buffer, length);
            bl->release(blob_handle.value(), NullCfg);
            blob_handle = std::nullopt;
        }
        else
        {
            HRZ_LOG_ERROR("No buffer available for GPU upload");
            status = ResourceStatus::Error;
        }
    }
}

template<my::BufferResource::BufferType TYPE>
void GpuBufferResource<TYPE>::destroy(
    BlobLibrary* bl,
    BlobAllocator*,
    JobScheduler* js,
    std::vector<my::ResourceHandle>& to_destroy)
{
    if (blob_handle.has_value())
    {
        bl->release(blob_handle.value(), NullCfg);
        blob_handle = std::nullopt;
    }

    if (std::holds_alternative<hrz_jobs::DecodeMeshoptBufferViewTicket>(meshopt_state))
    {
        const auto ticket = std::get<hrz_jobs::DecodeMeshoptBufferViewTicket>(meshopt_state);
        hrz_jobs::cancel_job(js, ticket);
    }
    meshopt_state = std::monostate{};

    if (!render_handle.is_null())
    {
        to_destroy.push_back(render_handle);
    }
}

template struct GpuBufferResource<my::BufferResource::Vertex>;
template struct GpuBufferResource<my::BufferResource::Index>;

} // namespace hrz::model
