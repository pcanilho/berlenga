// Which families and SIMD-group operations this Mac's Metal device has.
import CoreGraphics
import Metal
setvbuf(stdout, nil, _IONBF, 0)
let device = MTLCopyAllDevices().first ?? MTLCreateSystemDefaultDevice()!
print("device", device.name, "argument buffers tier", device.argumentBuffersSupport.rawValue)
let families: [(String, MTLGPUFamily)] = [("apple4", .apple4), ("apple5", .apple5), ("apple6", .apple6), ("apple7", .apple7), ("mac2", .mac2), ("metal3", .metal3)]
for (name, family) in families {
	print("family", name, device.supportsFamily(family))
}
let source = """
#include <metal_stdlib>
using namespace metal;
vertex float4 v(uint i [[vertex_id]]) { return float4(i & 1, i >> 1, 0, 1); }
fragment float4 reduce(float4 p [[position]]) { return float4(simd_broadcast_first(simd_min(uint(p.x)) + simd_or(uint(p.y)))); }
fragment float4 permute(float4 p [[position]]) { return float4(simd_broadcast_first(uint(p.x))); }
fragment float4 quad4(float4 p [[position]]) { return float4(quad_broadcast(uint(p.x), 0)); }
"""
let library = try! device.makeLibrary(source: source, options: nil)
for name in ["reduce", "permute", "quad4"] {
	let d = MTLRenderPipelineDescriptor()
	d.vertexFunction = library.makeFunction(name: "v")
	d.fragmentFunction = library.makeFunction(name: name)
	d.colorAttachments[0].pixelFormat = .rgba8Unorm
	do {
		_ = try device.makeRenderPipelineState(descriptor: d)
		print("pipeline", name, "ok")
	} catch {
		print("pipeline", name, "FAILED", error)
	}
}
