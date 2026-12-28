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

// Implementation of the GLSL sign() function for integer types
template<typename T, typename E = typename enable_if<is_integral<T>::value>::type>
inline T sign(T x)
{
    return select(select(select(x, T(0), x == T(0)), T(1), x > T(0)), T(-1), x < T(0));
}

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct Params
{
    packed_int3 scroll;
    int grid_size;
    packed_int3 probe_offset;
    int step_size;
    uint half_size;
    uint occlusion_index;
    int cascade;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    texture3d<uint> src_color [[id(0)]];
    array<texture3d<float, access::read_write>, 8> dst_occlusion [[id(1)]];
    texture3d<uint> src_facing [[id(9)]];
};

constant spvUnsafeArray<uint2, 11> _318 = spvUnsafeArray<uint2, 11>({ uint2(1u, 0u), uint2(3u, 1u), uint2(6u, 4u), uint2(10u), uint2(15u, 20u), uint2(21u, 35u), uint2(28u, 56u), uint2(36u, 84u), uint2(42u, 120u), uint2(46u, 162u), uint2(48u, 208u) });
constant spvUnsafeArray<uint, 256> _578 = spvUnsafeArray<uint, 256>({ 0u, 65536u, 256u, 1u, 131072u, 65792u, 512u, 65537u, 257u, 2u, 196608u, 131328u, 66048u, 768u, 131073u, 65793u, 513u, 65538u, 258u, 3u, 262144u, 196864u, 131584u, 66304u, 1024u, 196609u, 131329u, 66049u, 769u, 131074u, 65794u, 514u, 65539u, 259u, 4u, 327680u, 262400u, 197120u, 131840u, 66560u, 1280u, 262145u, 196865u, 131585u, 66305u, 1025u, 196610u, 131330u, 66050u, 770u, 131075u, 65795u, 515u, 65540u, 260u, 5u, 393216u, 327936u, 262656u, 197376u, 132096u, 66816u, 1536u, 327681u, 262401u, 197121u, 131841u, 66561u, 1281u, 262146u, 196866u, 131586u, 66306u, 1026u, 196611u, 131331u, 66051u, 771u, 131076u, 65796u, 516u, 65541u, 261u, 6u, 458752u, 393472u, 328192u, 262912u, 197632u, 132352u, 67072u, 1792u, 393217u, 327937u, 262657u, 197377u, 132097u, 66817u, 1537u, 327682u, 262402u, 197122u, 131842u, 66562u, 1282u, 262147u, 196867u, 131587u, 66307u, 1027u, 196612u, 131332u, 66052u, 772u, 131077u, 65797u, 517u, 65542u, 262u, 7u, 459008u, 393728u, 328448u, 263168u, 197888u, 132608u, 67328u, 458753u, 393473u, 328193u, 262913u, 197633u, 132353u, 67073u, 1793u, 393218u, 327938u, 262658u, 197378u, 132098u, 66818u, 1538u, 327683u, 262403u, 197123u, 131843u, 66563u, 1283u, 262148u, 196868u, 131588u, 66308u, 1028u, 196613u, 131333u, 66053u, 773u, 131078u, 65798u, 518u, 65543u, 263u, 459264u, 393984u, 328704u, 263424u, 198144u, 132864u, 459009u, 393729u, 328449u, 263169u, 197889u, 132609u, 67329u, 458754u, 393474u, 328194u, 262914u, 197634u, 132354u, 67074u, 1794u, 393219u, 327939u, 262659u, 197379u, 132099u, 66819u, 1539u, 327684u, 262404u, 197124u, 131844u, 66564u, 1284u, 262149u, 196869u, 131589u, 66309u, 1029u, 196614u, 131334u, 66054u, 774u, 131079u, 65799u, 519u, 459520u, 394240u, 328960u, 263680u, 198400u, 459265u, 393985u, 328705u, 263425u, 198145u, 132865u, 459010u, 393730u, 328450u, 263170u, 197890u, 132610u, 67330u, 458755u, 393475u, 328195u, 262915u, 197635u, 132355u, 67075u, 1795u, 393220u, 327940u, 262660u, 197380u, 132100u, 66820u, 1540u, 327685u, 262405u, 197125u, 131845u, 66565u, 1285u, 262150u, 196870u, 131590u, 66310u, 1030u, 196615u, 131335u, 66055u, 775u });

static inline __attribute__((always_inline))
uint get_facing(thread const int3& p_pos, threadgroup spvUnsafeArray<uint, 1024>& occlusion_facing)
{
    uint ofs = uint((((((p_pos.z * 8) * 2) * 8) * 2) + ((p_pos.y * 8) * 2)) + p_pos.x);
    uint v = occlusion_facing[ofs / 4u];
    return (v >> ((ofs % 4u) * 8u)) & 255u;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]])
{
    threadgroup spvUnsafeArray<uint, 1024> occlusion_facing;
    uint invocation_idx = gl_LocalInvocationID.x;
    int3 region = int3(gl_WorkGroupID);
    int3 region_offset = int3(-8);
    region_offset += ((region * int3(8)) * int3(2));
    region_offset += (int3(params.probe_offset) * int3(8));
    bool region_out_of_bounds = false;
    if (any(int3(params.scroll) != int3(0)))
    {
        int3 region_offset_to = region_offset + int3(16);
        uint3 scroll_mask = uint3(int3(params.scroll) != int3(0));
        int3 scroll_from = select(int3(0), int3(params.grid_size) + int3(params.scroll), int3(params.scroll) < int3(0));
        int3 scroll_to = select(int3(params.grid_size), int3(params.scroll), int3(params.scroll) > int3(0));
        if (all(((uint3(region_offset_to <= scroll_from) | uint3(region_offset >= scroll_to)) * scroll_mask) == scroll_mask))
        {
            region_out_of_bounds = true;
        }
    }
    int3 local_ofs = int3(uint3(invocation_idx % 4u, (invocation_idx % 16u) / 4u, invocation_idx / 16u)) * int3(4);
    if (!region_out_of_bounds)
    {
        for (int i = 0; i < 16; i++)
        {
            int3 offset = local_ofs + ((int3(i * 4) >> int3(0, 2, 4)) & int3(3));
            uint facing_pack = 0u;
            for (int j = 0; j < 4; j++)
            {
                int3 foffset = (region_offset + offset) + int3(j, 0, 0);
                bool _210 = all(foffset >= int3(0));
                bool _219;
                if (_210)
                {
                    _219 = all(foffset < int3(params.grid_size));
                }
                else
                {
                    _219 = _210;
                }
                if (_219)
                {
                    uint f = spvDescriptorSet0.src_facing.read(uint3(foffset)).x;
                    facing_pack |= (f << uint(j * 8));
                }
            }
            occlusion_facing[(((offset.z * 256) + (offset.y * 16)) + offset.x) / 4] = facing_pack;
        }
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    int _276;
    float occ;
    int3 major_axis;
    int3 _712;
    int3 _730;
    int3 _748;
    for (int _step = 0; _step < 22; _step++)
    {
        if (!region_out_of_bounds)
        {
            bool shrink = _step >= 11;
            if (shrink)
            {
                _276 = (11 - (_step - 11)) - 1;
            }
            else
            {
                _276 = _step;
            }
            int occ_step = _276;
            if (invocation_idx < _318[occ_step].x)
            {
                uint pv = _578[_318[occ_step].y + invocation_idx];
                int3 proc_abs = (int3(int(pv)) >> int3(0, 8, 16)) & int3(255);
                if (shrink)
                {
                    proc_abs = (int3(8) - proc_abs) - int3(1);
                }
                for (int i_1 = 0; i_1 < 8; i_1++)
                {
                    int3 bits = (int3(i_1) >> int3(0, 1, 2)) & int3(1);
                    int3 proc_sign = (bits * int3(2)) - int3(1);
                    int3 local_offset = (int3(8) + (proc_abs * proc_sign)) - (int3(1) - bits);
                    int3 offset_1 = local_offset + region_offset;
                    bool _640 = all(offset_1 >= int3(0));
                    bool _649;
                    if (_640)
                    {
                        _649 = all(offset_1 < int3(params.grid_size));
                    }
                    else
                    {
                        _649 = _640;
                    }
                    if (_649)
                    {
                        int3 param = local_offset;
                        uint facing = get_facing(param, occlusion_facing);
                        if (facing != 0u)
                        {
                            occ = 0.0;
                        }
                        else
                        {
                            if (_step == 0)
                            {
                                occ = 1.0;
                            }
                            else
                            {
                                int3 read_dir = -proc_sign;
                                if (proc_abs.x < proc_abs.y)
                                {
                                    if (proc_abs.z < proc_abs.y)
                                    {
                                        major_axis = int3(0, 1, 0);
                                    }
                                    else
                                    {
                                        major_axis = int3(0, 0, 1);
                                    }
                                }
                                else
                                {
                                    if (proc_abs.z < proc_abs.x)
                                    {
                                        major_axis = int3(1, 0, 0);
                                    }
                                    else
                                    {
                                        major_axis = int3(0, 0, 1);
                                    }
                                }
                                float avg = 0.0;
                                occ = 0.0;
                                if (proc_abs.x == 0)
                                {
                                    _712 = major_axis * read_dir;
                                }
                                else
                                {
                                    _712 = int3(0);
                                }
                                int3 read_x = (offset_1 + int3(read_dir.x, 0, 0)) + _712;
                                if (proc_abs.y == 0)
                                {
                                    _730 = major_axis * read_dir;
                                }
                                else
                                {
                                    _730 = int3(0);
                                }
                                int3 read_y = (offset_1 + int3(0, read_dir.y, 0)) + _730;
                                if (proc_abs.z == 0)
                                {
                                    _748 = major_axis * read_dir;
                                }
                                else
                                {
                                    _748 = int3(0);
                                }
                                int3 read_z = (offset_1 + int3(0, 0, read_dir.z)) + _748;
                                int3 param_1 = read_x - region_offset;
                                uint facing_x = get_facing(param_1, occlusion_facing);
                                if (facing_x == 0u)
                                {
                                    bool _769 = all(read_x >= int3(0));
                                    bool _778;
                                    if (_769)
                                    {
                                        _778 = all(read_x < int3(params.grid_size));
                                    }
                                    else
                                    {
                                        _778 = _769;
                                    }
                                    if (_778)
                                    {
                                        spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                        occ += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_x)).x;
                                        avg += 1.0;
                                    }
                                }
                                else
                                {
                                    if (proc_abs.x != 0)
                                    {
                                        avg += 1.0;
                                    }
                                }
                                int3 param_2 = read_y - region_offset;
                                uint facing_y = get_facing(param_2, occlusion_facing);
                                if (facing_y == 0u)
                                {
                                    bool _820 = all(read_y >= int3(0));
                                    bool _829;
                                    if (_820)
                                    {
                                        _829 = all(read_y < int3(params.grid_size));
                                    }
                                    else
                                    {
                                        _829 = _820;
                                    }
                                    if (_829)
                                    {
                                        spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                        occ += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_y)).x;
                                        avg += 1.0;
                                    }
                                }
                                else
                                {
                                    if (proc_abs.y != 0)
                                    {
                                        avg += 1.0;
                                    }
                                }
                                int3 param_3 = read_z - region_offset;
                                uint facing_z = get_facing(param_3, occlusion_facing);
                                if (facing_z == 0u)
                                {
                                    bool _863 = all(read_z >= int3(0));
                                    bool _872;
                                    if (_863)
                                    {
                                        _872 = all(read_z < int3(params.grid_size));
                                    }
                                    else
                                    {
                                        _872 = _863;
                                    }
                                    if (_872)
                                    {
                                        spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                        occ += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_z)).x;
                                        avg += 1.0;
                                    }
                                }
                                else
                                {
                                    if (proc_abs.z != 0)
                                    {
                                        avg += 1.0;
                                    }
                                }
                                if (avg > 0.0)
                                {
                                    occ /= avg;
                                }
                            }
                        }
                        spvDescriptorSet0.dst_occlusion[params.occlusion_index].write(float4(occ), uint3(offset_1));
                    }
                }
            }
        }
        threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    }
    if (!region_out_of_bounds)
    {
        for (int i_2 = 0; i_2 < 64; i_2++)
        {
            int3 local_offset_1 = local_ofs + ((int3(i_2) >> int3(0, 2, 4)) & int3(3));
            int3 offset_2 = region_offset + local_offset_1;
            bool _938 = all(offset_2 >= int3(0));
            bool _947;
            if (_938)
            {
                _947 = all(offset_2 < int3(params.grid_size));
            }
            else
            {
                _947 = _938;
            }
            if (_947)
            {
                int3 param_4 = local_offset_1;
                uint facing_1 = get_facing(param_4, occlusion_facing);
                if (facing_1 != 0u)
                {
                    int3 proc_pos = local_offset_1 - int3(8);
                    proc_pos += int3(proc_pos >= int3(0));
                    float avg_1 = 0.0;
                    float occ_1 = 0.0;
                    int3 read_dir_1 = -sign(proc_pos);
                    int3 read_dir_x = int3(read_dir_1.x, 0, 0);
                    int3 read_dir_y = int3(0, read_dir_1.y, 0);
                    int3 read_dir_z = int3(0, 0, read_dir_1.z);
                    uint3 facing_pos = (uint3(facing_1) >> uint3(0u, 1u, 2u)) & uint3(1u);
                    uint3 facing_neg = (uint3(facing_1) >> uint3(3u, 4u, 5u)) & uint3(1u);
                    bool3 read_valid = select(facing_neg, facing_pos, read_dir_1 > int3(0)) != uint3(0u);
                    if (read_valid.x)
                    {
                        int3 read_offset = local_offset_1 + read_dir_x;
                        int3 param_5 = read_offset;
                        uint f_1 = get_facing(param_5, occlusion_facing);
                        if (f_1 == 0u)
                        {
                            read_offset += region_offset;
                            bool _1025 = all(read_offset >= int3(0));
                            bool _1034;
                            if (_1025)
                            {
                                _1034 = all(read_offset < int3(params.grid_size));
                            }
                            else
                            {
                                _1034 = _1025;
                            }
                            if (_1034)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (read_valid.y)
                    {
                        int3 read_offset_1 = local_offset_1 + read_dir_y;
                        int3 param_6 = read_offset_1;
                        uint f_2 = get_facing(param_6, occlusion_facing);
                        if (f_2 == 0u)
                        {
                            read_offset_1 += region_offset;
                            bool _1069 = all(read_offset_1 >= int3(0));
                            bool _1078;
                            if (_1069)
                            {
                                _1078 = all(read_offset_1 < int3(params.grid_size));
                            }
                            else
                            {
                                _1078 = _1069;
                            }
                            if (_1078)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset_1)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (read_valid.z)
                    {
                        int3 read_offset_2 = local_offset_1 + read_dir_z;
                        int3 param_7 = read_offset_2;
                        uint f_3 = get_facing(param_7, occlusion_facing);
                        if (f_3 == 0u)
                        {
                            read_offset_2 += region_offset;
                            bool _1113 = all(read_offset_2 >= int3(0));
                            bool _1122;
                            if (_1113)
                            {
                                _1122 = all(read_offset_2 < int3(params.grid_size));
                            }
                            else
                            {
                                _1122 = _1113;
                            }
                            if (_1122)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset_2)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (all(read_valid.yz))
                    {
                        int3 read_offset_3 = (local_offset_1 + read_dir_y) + read_dir_z;
                        int3 param_8 = read_offset_3;
                        uint f_4 = get_facing(param_8, occlusion_facing);
                        if (f_4 == 0u)
                        {
                            read_offset_3 += region_offset;
                            bool _1161 = all(read_offset_3 >= int3(0));
                            bool _1170;
                            if (_1161)
                            {
                                _1170 = all(read_offset_3 < int3(params.grid_size));
                            }
                            else
                            {
                                _1170 = _1161;
                            }
                            if (_1170)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset_3)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (all(read_valid.xz))
                    {
                        int3 read_offset_4 = (local_offset_1 + read_dir_x) + read_dir_z;
                        int3 param_9 = read_offset_4;
                        uint f_5 = get_facing(param_9, occlusion_facing);
                        if (f_5 == 0u)
                        {
                            read_offset_4 += region_offset;
                            bool _1208 = all(read_offset_4 >= int3(0));
                            bool _1217;
                            if (_1208)
                            {
                                _1217 = all(read_offset_4 < int3(params.grid_size));
                            }
                            else
                            {
                                _1217 = _1208;
                            }
                            if (_1217)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset_4)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (all(read_valid.xy))
                    {
                        int3 read_offset_5 = (local_offset_1 + read_dir_x) + read_dir_y;
                        int3 param_10 = read_offset_5;
                        uint f_6 = get_facing(param_10, occlusion_facing);
                        if (f_6 == 0u)
                        {
                            read_offset_5 += region_offset;
                            bool _1255 = all(read_offset_5 >= int3(0));
                            bool _1264;
                            if (_1255)
                            {
                                _1264 = all(read_offset_5 < int3(params.grid_size));
                            }
                            else
                            {
                                _1264 = _1255;
                            }
                            if (_1264)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset_5)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (all(read_valid))
                    {
                        int3 read_offset_6 = local_offset_1 + read_dir_1;
                        int3 param_11 = read_offset_6;
                        uint f_7 = get_facing(param_11, occlusion_facing);
                        if (f_7 == 0u)
                        {
                            read_offset_6 += region_offset;
                            bool _1299 = all(read_offset_6 >= int3(0));
                            bool _1308;
                            if (_1299)
                            {
                                _1308 = all(read_offset_6 < int3(params.grid_size));
                            }
                            else
                            {
                                _1308 = _1299;
                            }
                            if (_1308)
                            {
                                spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                                occ_1 += spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(read_offset_6)).x;
                                avg_1 += 1.0;
                            }
                        }
                    }
                    if (avg_1 > 0.0)
                    {
                        occ_1 /= avg_1;
                    }
                    spvDescriptorSet0.dst_occlusion[params.occlusion_index].write(float4(occ_1), uint3(offset_2));
                }
            }
        }
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    if (region_out_of_bounds)
    {
        return;
    }
    for (int i_3 = 0; i_3 < 64; i_3++)
    {
        int3 local_offset_2 = local_ofs + ((int3(i_3) >> int3(0, 2, 4)) & int3(3));
        int3 offset_3 = region_offset + local_offset_2;
        bool _1363 = all(offset_3 >= int3(0));
        bool _1372;
        if (_1363)
        {
            _1372 = all(offset_3 < int3(params.grid_size));
        }
        else
        {
            _1372 = _1363;
        }
        if (_1372)
        {
            int3 param_12 = local_offset_2;
            uint facing_2 = get_facing(param_12, occlusion_facing);
            if (facing_2 == 0u)
            {
                int3 proc_pos_1 = local_offset_2 - int3(8);
                proc_pos_1 += int3(proc_pos_1 >= int3(0));
                int3 proc_abs_1 = abs(proc_pos_1);
                int3 read_dir_2 = sign(proc_pos_1);
                int3 read_dir_x_1 = int3(read_dir_2.x, 0, 0);
                int3 read_dir_y_1 = int3(0, read_dir_2.y, 0);
                int3 read_dir_z_1 = int3(0, 0, read_dir_2.z);
                uint3 read_mask = select(uint3(1u, 2u, 4u), uint3(8u, 16u, 32u), read_dir_2 > int3(0));
                uint3 block_mask = select(uint3(1u, 2u, 4u), uint3(8u, 16u, 32u), read_dir_2 < int3(0));
                block_mask = uint3(0u);
                float visible = 0.0;
                float occlude_total = 0.0;
                if (proc_abs_1.x < 8)
                {
                    int3 read_offset_7 = local_offset_2 + read_dir_x_1;
                    int3 param_13 = read_offset_7;
                    uint x_mask = get_facing(param_13, occlusion_facing);
                    if (x_mask != 0u)
                    {
                        read_offset_7 += region_offset;
                        bool _1444 = all(read_offset_7 >= int3(0));
                        bool _1453;
                        if (_1444)
                        {
                            _1453 = all(read_offset_7 < int3(params.grid_size));
                        }
                        else
                        {
                            _1453 = _1444;
                        }
                        if (_1453)
                        {
                            occlude_total += 1.0;
                            bool _1462 = (x_mask & read_mask.x) != 0u;
                            bool _1471;
                            if (_1462)
                            {
                                _1471 = !((x_mask & block_mask.x) != 0u);
                            }
                            else
                            {
                                _1471 = _1462;
                            }
                            if (_1471)
                            {
                                visible += 1.0;
                            }
                        }
                    }
                }
                if (proc_abs_1.y < 8)
                {
                    int3 read_offset_8 = local_offset_2 + read_dir_y_1;
                    int3 param_14 = read_offset_8;
                    uint y_mask = get_facing(param_14, occlusion_facing);
                    if (y_mask != 0u)
                    {
                        read_offset_8 += region_offset;
                        bool _1498 = all(read_offset_8 >= int3(0));
                        bool _1507;
                        if (_1498)
                        {
                            _1507 = all(read_offset_8 < int3(params.grid_size));
                        }
                        else
                        {
                            _1507 = _1498;
                        }
                        if (_1507)
                        {
                            occlude_total += 1.0;
                            bool _1516 = (y_mask & read_mask.y) != 0u;
                            bool _1525;
                            if (_1516)
                            {
                                _1525 = !((y_mask & block_mask.y) != 0u);
                            }
                            else
                            {
                                _1525 = _1516;
                            }
                            if (_1525)
                            {
                                visible += 1.0;
                            }
                        }
                    }
                }
                if (proc_abs_1.z < 8)
                {
                    int3 read_offset_9 = local_offset_2 + read_dir_z_1;
                    int3 param_15 = read_offset_9;
                    uint z_mask = get_facing(param_15, occlusion_facing);
                    if (z_mask != 0u)
                    {
                        read_offset_9 += region_offset;
                        bool _1552 = all(read_offset_9 >= int3(0));
                        bool _1561;
                        if (_1552)
                        {
                            _1561 = all(read_offset_9 < int3(params.grid_size));
                        }
                        else
                        {
                            _1561 = _1552;
                        }
                        if (_1561)
                        {
                            occlude_total += 1.0;
                            bool _1570 = (z_mask & read_mask.z) != 0u;
                            bool _1579;
                            if (_1570)
                            {
                                _1579 = !((z_mask & block_mask.z) != 0u);
                            }
                            else
                            {
                                _1579 = _1570;
                            }
                            if (_1579)
                            {
                                visible += 1.0;
                            }
                        }
                    }
                }
                read_mask = select(uint3(1u, 2u, 4u), uint3(8u, 16u, 32u), read_dir_2 < int3(0));
                block_mask = select(uint3(1u, 2u, 4u), uint3(8u, 16u, 32u), read_dir_2 > int3(0));
                block_mask = uint3(0u);
                if (proc_abs_1.x == 1)
                {
                    int3 read_offset_10 = local_offset_2 - read_dir_x_1;
                    int3 param_16 = read_offset_10;
                    uint x_mask_1 = get_facing(param_16, occlusion_facing);
                    if (x_mask_1 != 0u)
                    {
                        read_offset_10 += region_offset;
                        bool _1612 = all(read_offset_10 >= int3(0));
                        bool _1621;
                        if (_1612)
                        {
                            _1621 = all(read_offset_10 < int3(params.grid_size));
                        }
                        else
                        {
                            _1621 = _1612;
                        }
                        if (_1621)
                        {
                            occlude_total += 1.0;
                            bool _1630 = (x_mask_1 & read_mask.x) != 0u;
                            bool _1639;
                            if (_1630)
                            {
                                _1639 = !((x_mask_1 & block_mask.x) != 0u);
                            }
                            else
                            {
                                _1639 = _1630;
                            }
                            if (_1639)
                            {
                                visible += 1.0;
                            }
                        }
                    }
                }
                if (proc_abs_1.y == 1)
                {
                    int3 read_offset_11 = local_offset_2 - read_dir_y_1;
                    int3 param_17 = read_offset_11;
                    uint y_mask_1 = get_facing(param_17, occlusion_facing);
                    if (y_mask_1 != 0u)
                    {
                        read_offset_11 += region_offset;
                        bool _1666 = all(read_offset_11 >= int3(0));
                        bool _1675;
                        if (_1666)
                        {
                            _1675 = all(read_offset_11 < int3(params.grid_size));
                        }
                        else
                        {
                            _1675 = _1666;
                        }
                        if (_1675)
                        {
                            occlude_total += 1.0;
                            bool _1684 = (y_mask_1 & read_mask.y) != 0u;
                            bool _1693;
                            if (_1684)
                            {
                                _1693 = !((y_mask_1 & block_mask.y) != 0u);
                            }
                            else
                            {
                                _1693 = _1684;
                            }
                            if (_1693)
                            {
                                visible += 1.0;
                            }
                        }
                    }
                }
                if (proc_abs_1.z == 1)
                {
                    int3 read_offset_12 = local_offset_2 - read_dir_z_1;
                    int3 param_18 = read_offset_12;
                    uint z_mask_1 = get_facing(param_18, occlusion_facing);
                    if (z_mask_1 != 0u)
                    {
                        read_offset_12 += region_offset;
                        bool _1720 = all(read_offset_12 >= int3(0));
                        bool _1729;
                        if (_1720)
                        {
                            _1729 = all(read_offset_12 < int3(params.grid_size));
                        }
                        else
                        {
                            _1729 = _1720;
                        }
                        if (_1729)
                        {
                            occlude_total += 1.0;
                            bool _1738 = (z_mask_1 & read_mask.z) != 0u;
                            bool _1747;
                            if (_1738)
                            {
                                _1747 = !((z_mask_1 & block_mask.z) != 0u);
                            }
                            else
                            {
                                _1747 = _1738;
                            }
                            if (_1747)
                            {
                                visible += 1.0;
                            }
                        }
                    }
                }
                if (occlude_total > 0.0)
                {
                    spvImageFence(spvDescriptorSet0.dst_occlusion[params.occlusion_index]);
                    float occ_2 = spvDescriptorSet0.dst_occlusion[params.occlusion_index].read(uint3(offset_3)).x;
                    occ_2 *= (visible / occlude_total);
                    spvDescriptorSet0.dst_occlusion[params.occlusion_index].write(float4(occ_2), uint3(offset_3));
                }
            }
        }
    }
}

