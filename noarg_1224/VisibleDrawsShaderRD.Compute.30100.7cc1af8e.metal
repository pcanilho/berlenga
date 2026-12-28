#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

struct Params
{
    float4x4 inv_projection;
    int2 origin;
    int2 size;
    uint item_count;
    uint flags;
    uint pad0;
    uint pad1;
};

struct Item
{
    float3 box_min;
    uint slot;
    float3 box_max;
    uint serial;
    spvUnsafeArray<uint, 9> args;
    spvUnsafeArray<uint, 3> pad;
};

struct Item_1
{
    packed_float3 box_min;
    uint slot;
    packed_float3 box_max;
    uint serial;
    uint args[9];
    uint pad[3];
};

struct Items
{
    Item_1 data[1];
};

struct Slot
{
    uint visible;
    uint drawn_serial;
    uint seen_serial;
    uint args[9];
    uint pad[4];
};

struct Slots
{
    Slot data[1];
};

kernel void main0(device Items& __restrict items [[buffer(0)]], device Slots& __restrict slots [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= params.item_count)
    {
        return;
    }
    Item _54;
    _54.box_min = float3(items.data[i].box_min);
    _54.slot = items.data[i].slot;
    _54.box_max = float3(items.data[i].box_max);
    _54.serial = items.data[i].serial;
    _54.args[0] = items.data[i].args[0];
    _54.args[1] = items.data[i].args[1];
    _54.args[2] = items.data[i].args[2];
    _54.args[3] = items.data[i].args[3];
    _54.args[4] = items.data[i].args[4];
    _54.args[5] = items.data[i].args[5];
    _54.args[6] = items.data[i].args[6];
    _54.args[7] = items.data[i].args[7];
    _54.args[8] = items.data[i].args[8];
    _54.pad[0] = items.data[i].pad[0];
    _54.pad[1] = items.data[i].pad[1];
    _54.pad[2] = items.data[i].pad[2];
    Item item = _54;
    bool _71 = slots.data[item.slot].visible != 0u;
    bool _81;
    if (!_71)
    {
        _81 = (params.flags & 1u) != 0u;
    }
    else
    {
        _81 = _71;
    }
    bool seen = _81;
    bool _93;
    if (seen)
    {
        _93 = slots.data[item.slot].drawn_serial != item.serial;
    }
    else
    {
        _93 = seen;
    }
    bool draw = _93;
    slots.data[item.slot].visible = 0u;
    if (seen)
    {
        slots.data[item.slot].seen_serial = item.serial;
    }
    if (draw)
    {
        slots.data[item.slot].drawn_serial = item.serial;
    }
    uint _126;
    for (uint a = 0u; a < 9u; a++)
    {
        if (draw)
        {
            _126 = item.args[a];
        }
        else
        {
            _126 = 0u;
        }
        slots.data[item.slot].args[a] = _126;
    }
}

