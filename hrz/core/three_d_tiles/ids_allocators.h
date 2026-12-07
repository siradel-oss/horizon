// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

#pragma once

#include "absl/container/btree_map.h"
#include "hrz/core/three_d_tiles/handles.h"
#include "hrz/fnd/flat_hash_map.h"

#include <cstdint>
#include <optional>

namespace hrz::three_d_tiles
{

struct VectorDataAttributesRequestOwner
{
    TilesetH tileset;
    uint32_t tile;
    SubtileH subtile;
};

struct VectorDataLayerRequestOwner
{
    TilesetH root_tileset;
};

class VectorDataRequestIdAllocators
{
    hrz::flat_hash_map<uint64_t, VectorDataAttributesRequestOwner> _attributes_request_to_owner;
    hrz::flat_hash_map<uint64_t, VectorDataLayerRequestOwner> _layer_request_to_owner;
    uint64_t _next_request_id{1};

public:
    VectorDataAttributesRequestId acquire_attributes_request_id(
        const VectorDataAttributesRequestOwner& owner);

    VectorDataLayerRequestId acquire_layer_request_id(const VectorDataLayerRequestOwner& owner);

    std::optional<VectorDataAttributesRequestOwner> get_owner(
        VectorDataAttributesRequestId request_id) const;

    std::optional<VectorDataLayerRequestOwner> get_owner(VectorDataLayerRequestId request_id) const;

    void release(VectorDataLayerRequestId request_id);
    void release(VectorDataAttributesRequestId request_id);
};

struct ObjectReferenceRangeOwner
{
    TilesetH tileset;
    uint32_t tile;
    SubtileH subtile;
};

// Object references are a pair of two uint32s. The upper 8 bits contain the
// system ID, we can't use those bits. This leaves us with 56 bits (24-bit
// complementary id & 32-bit object id) to work with.
//
// Only the 32-bit object id can be written dynamically in the fragment shader
// to address batches, so an entire range owned by a subtile can only be
// represented by the lower 32 bits.
//
// So this manager allocates ranges of integers for subtiles, based on the number
// of batches in each subtile. When such a range would cross a 32-bit boundary,
// its base is aligned up to the next 32-bit boundary. Then we can retrieve
// the owner of a given object reference by looking up the range containing it.
//
// Note that none of the 56 bits are ever reused but it shouldn't be an issue
// since, even if allocating a million batches per second, we wouldn't overflow
// for over 2000 years.
//
// If this ever becomes an issue (it won't), we could implement a smarter
// strategy based on an allocator, for example a TLSF allocator.
class ObjectReferenceRangeAllocator
{
    struct Range : public ObjectReferenceRangeOwner
    {
        uint32_t count;

        Range(const ObjectReferenceRangeOwner& owner, uint32_t count_) :
            ObjectReferenceRangeOwner(owner), count(count_)
        {
        }
    };

    uint64_t _next_range_base{1};
    absl::btree_map<uint64_t, Range> _base_to_owner;

    using ConstRangeIterator = absl::btree_map<uint64_t, Range>::const_iterator;

    ConstRangeIterator find_range(uint64_t global_object_id) const;

public:
    uint64_t allocate(uint32_t count, const ObjectReferenceRangeOwner& owner);

    void release(uint64_t range_base);

    // Returns the owner of the range containing the given object reference, and
    // the object index in the range.
    std::optional<std::pair<ObjectReferenceRangeOwner, uint32_t>> get_owner(
        uint64_t global_object_id) const;
};

} // namespace hrz::three_d_tiles
