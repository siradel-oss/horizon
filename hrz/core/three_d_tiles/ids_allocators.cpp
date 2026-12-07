// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#include "hrz/core/three_d_tiles/ids_allocators.h"

namespace hrz::three_d_tiles
{

VectorDataAttributesRequestId VectorDataRequestIdAllocators::acquire_attributes_request_id(
    const VectorDataAttributesRequestOwner& owner)
{
    const uint64_t request_id = _next_request_id++;
    _attributes_request_to_owner[request_id] = owner;
    return VectorDataAttributesRequestId{request_id};
}

VectorDataLayerRequestId VectorDataRequestIdAllocators::acquire_layer_request_id(
    const VectorDataLayerRequestOwner& owner)
{
    const uint64_t request_id = _next_request_id++;
    _layer_request_to_owner[request_id] = owner;
    return VectorDataLayerRequestId{request_id};
}

std::optional<VectorDataAttributesRequestOwner> VectorDataRequestIdAllocators::get_owner(
    VectorDataAttributesRequestId request_id) const
{
    if (const auto it = _attributes_request_to_owner.find(request_id.id);
        it != _attributes_request_to_owner.end())
    {
        return it->second;
    }
    return std::nullopt;
}

std::optional<VectorDataLayerRequestOwner> VectorDataRequestIdAllocators::get_owner(
    VectorDataLayerRequestId request_id) const
{
    if (const auto it = _layer_request_to_owner.find(request_id.id);
        it != _layer_request_to_owner.end())
    {
        return it->second;
    }
    return std::nullopt;
}

void VectorDataRequestIdAllocators::release(VectorDataLayerRequestId request_id)
{
    _layer_request_to_owner.erase(request_id.id);
}

void VectorDataRequestIdAllocators::release(VectorDataAttributesRequestId request_id)
{
    _attributes_request_to_owner.erase(request_id.id);
}

ObjectReferenceRangeAllocator::ConstRangeIterator ObjectReferenceRangeAllocator::find_range(
    uint64_t global_object_id) const
{
    // "it" points to the first range that is > global_object_id. So we need the
    // one before it (if it exists).
    auto it = _base_to_owner.upper_bound(global_object_id);
    if (it == _base_to_owner.begin()) return _base_to_owner.end();

    --it;

    if (global_object_id >= it->first + it->second.count)
    {
        return _base_to_owner.end();
    }

    return it;
}

uint64_t ObjectReferenceRangeAllocator::allocate(
    uint32_t count,
    const ObjectReferenceRangeOwner& owner)
{
    if (count < 1) count = 1;

    // When we would cross a 32-bit boundary, align up to it.
    if (((_next_range_base + count - 1) >> 32) != (_next_range_base >> 32))
    {
        _next_range_base = ((_next_range_base >> 32) + 1) << 32;
    }
    assert(((_next_range_base + count - 1) >> 32) == (_next_range_base >> 32));

    const auto base = _next_range_base;
    _next_range_base += count;

    _base_to_owner.emplace(base, Range(owner, count));

    return base;
}

void ObjectReferenceRangeAllocator::release(uint64_t range_base)
{
    const auto it = _base_to_owner.find(range_base);
    assert(it != _base_to_owner.end());
    _base_to_owner.erase(it);
}

std::optional<std::pair<ObjectReferenceRangeOwner, uint32_t>> ObjectReferenceRangeAllocator::
    get_owner(uint64_t global_object_id) const
{
    const auto it = find_range(global_object_id);
    if (it == _base_to_owner.end()) return std::nullopt;

    return std::make_pair(it->second, static_cast<uint32_t>(global_object_id - it->first));
}

} // namespace hrz::three_d_tiles
