// Berlenga: one draw under a shading rate image on Direct3D 12's software device (WARP), without the engine. Tells a fault
// of the engine's driver from one of the device. Each case runs in a process of its own: a crash is an answer.
//   d3d12_rates.exe key=value ...   prints CASE ... left L, right R: is the fragment coarse where 1x1 / 2x2 is asked
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#define CHECK(m_call)                                                        \
	do {                                                                     \
		HRESULT hr_ = (m_call);                                              \
		if (FAILED(hr_)) {                                                   \
			printf("FAILED %s: 0x%08lx\n", #m_call, (unsigned long)hr_);     \
			fflush(stdout);                                                  \
			ExitProcess(3);                                                  \
		}                                                                    \
	} while (0)

static std::map<std::string, std::string> args;

static int arg(const char *p_name, int p_default) {
	auto it = args.find(p_name);
	return it == args.end() ? p_default : atoi(it->second.c_str());
}

static std::vector<char> load(const std::string &p_path) {
	std::ifstream file(p_path, std::ios::binary);
	if (!file) {
		printf("FAILED no file %s\n", p_path.c_str());
		ExitProcess(3);
	}
	return std::vector<char>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

static ID3D12Device *device = nullptr;

static ID3D12Resource *texture(DXGI_FORMAT p_format, UINT p_width, UINT p_height, D3D12_RESOURCE_FLAGS p_flags, D3D12_RESOURCE_STATES p_state, const D3D12_CLEAR_VALUE *p_clear) {
	D3D12_HEAP_PROPERTIES heap = {};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = p_width;
	desc.Height = p_height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = p_format;
	desc.SampleDesc.Count = 1;
	desc.Flags = p_flags;
	ID3D12Resource *resource = nullptr;
	CHECK(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, p_state, p_clear, IID_PPV_ARGS(&resource)));
	return resource;
}

static ID3D12Resource *buffer(UINT64 p_size, D3D12_HEAP_TYPE p_heap) {
	D3D12_HEAP_PROPERTIES heap = {};
	heap.Type = p_heap;
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = p_size;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	ID3D12Resource *resource = nullptr;
	CHECK(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, p_heap == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&resource)));
	return resource;
}

static void barrier(ID3D12GraphicsCommandList5 *p_list, ID3D12Resource *p_resource, D3D12_RESOURCE_STATES p_from, D3D12_RESOURCE_STATES p_to) {
	D3D12_RESOURCE_BARRIER b = {};
	b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	b.Transition.pResource = p_resource;
	b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	b.Transition.StateBefore = p_from;
	b.Transition.StateAfter = p_to;
	p_list->ResourceBarrier(1, &b);
}

int main(int argc, char **argv) {
	std::string name;
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		size_t eq = a.find('=');
		args[a.substr(0, eq)] = eq == std::string::npos ? "1" : a.substr(eq + 1);
		name += (i > 1 ? " " : "") + a;
	}
	const UINT width = arg("width", 640);
	const UINT height = arg("height", 360);
	const int depth = arg("depth", 0); // 0 none, 1 D32, 2 D32S8, 3 D24S8, 4 D16
	const int test = arg("test", 1);
	const int write = arg("write", 1);
	const int image = arg("image", 1); // 0: the command list's rate alone
	const int full = arg("full", 0); // Combiners pass the image by.

	if (arg("debug", 0)) {
		ID3D12Debug *debug = nullptr;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
			debug->EnableDebugLayer();
		}
	}
	IDXGIFactory4 *factory = nullptr;
	CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
	IDXGIAdapter *adapter = nullptr;
	CHECK(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
	CHECK(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
	D3D12_FEATURE_DATA_D3D12_OPTIONS6 options = {};
	CHECK(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &options, sizeof(options)));
	const UINT tile = options.ShadingRateImageTileSize;
	char module[MAX_PATH] = "";
	GetModuleFileNameA(GetModuleHandleA("d3d10warp.dll"), module, MAX_PATH);
	printf("tier %d, tile %u, %s\n", (int)options.VariableShadingRateTier, tile, module);
	fflush(stdout);
	if (options.VariableShadingRateTier < D3D12_VARIABLE_SHADING_RATE_TIER_2) {
		printf("CASE %s: no shading rate image\n", name.c_str());
		return 4;
	}

	ID3D12CommandQueue *queue = nullptr;
	D3D12_COMMAND_QUEUE_DESC queue_desc = {};
	CHECK(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)));
	ID3D12CommandAllocator *allocator = nullptr;
	CHECK(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
	ID3D12GraphicsCommandList5 *list = nullptr;
	CHECK(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&list)));

	D3D12_ROOT_PARAMETER parameter = {};
	parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	parameter.Constants.Num32BitValues = 1;
	D3D12_ROOT_SIGNATURE_DESC root_desc = {};
	root_desc.NumParameters = 1;
	root_desc.pParameters = &parameter;
	ID3DBlob *blob = nullptr;
	CHECK(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
	ID3D12RootSignature *root = nullptr;
	CHECK(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));

	static const DXGI_FORMAT DEPTHS[] = { DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_D16_UNORM };
	const std::string shader = args.count("shader") ? args["shader"] : "plain";
	const std::string model = args.count("sm") ? args["sm"] : "60";
	std::vector<char> vs = load("vs_" + shader + "_" + model + ".cso");
	std::vector<char> ps = load("ps_" + shader + "_" + model + ".cso");
	D3D12_GRAPHICS_PIPELINE_STATE_DESC pso = {};
	pso.pRootSignature = root;
	pso.VS = { vs.data(), vs.size() };
	pso.PS = { ps.data(), ps.size() };
	pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	pso.SampleMask = 0xffffffff;
	pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	pso.RasterizerState.DepthClipEnable = TRUE;
	pso.RasterizerState.AntialiasedLineEnable = arg("line_aa", 0);
	pso.DepthStencilState.DepthEnable = depth && test;
	pso.DepthStencilState.DepthWriteMask = write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
	pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	pso.NumRenderTargets = 1;
	pso.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
	pso.DSVFormat = DEPTHS[depth];
	pso.SampleDesc.Count = 1;
	ID3D12PipelineState *pipeline = nullptr;
	CHECK(device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipeline)));

	D3D12_CLEAR_VALUE clear = {};
	clear.Format = pso.RTVFormats[0];
	ID3D12Resource *color = texture(pso.RTVFormats[0], width, height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
	D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
	heap_desc.NumDescriptors = 1;
	heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	ID3D12DescriptorHeap *rtvs = nullptr;
	CHECK(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&rtvs)));
	D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
	device->CreateRenderTargetView(color, nullptr, rtv);
	D3D12_CPU_DESCRIPTOR_HANDLE dsv = {};
	if (depth) {
		D3D12_CLEAR_VALUE depth_clear = {};
		depth_clear.Format = DEPTHS[depth];
		ID3D12Resource *depth_texture = texture(DEPTHS[depth], width, height, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE, &depth_clear);
		heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
		ID3D12DescriptorHeap *dsvs = nullptr;
		CHECK(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&dsvs)));
		dsv = dsvs->GetCPUDescriptorHandleForHeapStart();
		device->CreateDepthStencilView(depth_texture, nullptr, dsv);
	}

	// The rates: 1x1 on the left, 2x2 on the right.
	const UINT tiles_x = (width + tile - 1) / tile;
	const UINT tiles_y = (height + tile - 1) / tile;
	ID3D12Resource *rates = texture(DXGI_FORMAT_R8_UINT, tiles_x, tiles_y, arg("uav", 1) ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, nullptr);
	const UINT rates_pitch = (tiles_x + 255) & ~255u;
	ID3D12Resource *upload = buffer((UINT64)rates_pitch * tiles_y, D3D12_HEAP_TYPE_UPLOAD);
	uint8_t *mapped = nullptr;
	CHECK(upload->Map(0, nullptr, (void **)&mapped));
	for (UINT y = 0; y < tiles_y; y++) {
		for (UINT x = 0; x < tiles_x; x++) {
			mapped[y * rates_pitch + x] = x < tiles_x / 2 ? D3D12_SHADING_RATE_1X1 : D3D12_SHADING_RATE_2X2;
		}
	}
	upload->Unmap(0, nullptr);
	D3D12_TEXTURE_COPY_LOCATION to = {};
	to.pResource = rates;
	to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	D3D12_TEXTURE_COPY_LOCATION from = {};
	from.pResource = upload;
	from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	from.PlacedFootprint.Footprint = { DXGI_FORMAT_R8_UINT, tiles_x, tiles_y, 1, rates_pitch };
	list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
	barrier(list, rates, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE);

	const float black[4] = {};
	list->OMSetRenderTargets(1, &rtv, FALSE, depth ? &dsv : nullptr);
	list->ClearRenderTargetView(rtv, black, 0, nullptr);
	if (depth) {
		list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
	}
	D3D12_VIEWPORT viewport = { 0, 0, (float)width, (float)height, 0, 1 };
	D3D12_RECT scissor = { 0, 0, (LONG)width, (LONG)height };
	list->RSSetViewports(1, &viewport);
	list->RSSetScissorRects(1, &scissor);
	list->SetGraphicsRootSignature(root);
	const float slope = (float)arg("slope", 0);
	list->SetGraphicsRoot32BitConstants(0, 1, &slope, 0);
	list->SetPipelineState(pipeline);
	list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	D3D12_SHADING_RATE_COMBINER combiners[2] = { D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, image && !full ? (D3D12_SHADING_RATE_COMBINER)arg("combiner", D3D12_SHADING_RATE_COMBINER_OVERRIDE) : D3D12_SHADING_RATE_COMBINER_PASSTHROUGH };
	if (image) {
		list->RSSetShadingRateImage(rates);
	}
	list->RSSetShadingRate(image ? D3D12_SHADING_RATE_1X1 : (D3D12_SHADING_RATE)arg("rate", D3D12_SHADING_RATE_2X2), combiners);
	list->DrawInstanced(6, 1, 0, 0);

	barrier(list, color, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
	const UINT pitch = (width * 8 + 255) & ~255u;
	ID3D12Resource *readback = buffer((UINT64)pitch * height, D3D12_HEAP_TYPE_READBACK);
	from.pResource = color;
	from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	from.SubresourceIndex = 0;
	to.pResource = readback;
	to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	to.PlacedFootprint = {};
	to.PlacedFootprint.Footprint = { pso.RTVFormats[0], width, height, 1, pitch };
	list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
	CHECK(list->Close());
	ID3D12CommandList *lists[] = { list };
	queue->ExecuteCommandLists(1, lists);
	ID3D12Fence *fence = nullptr;
	CHECK(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
	CHECK(queue->Signal(fence, 1));
	CHECK(fence->SetEventOnCompletion(1, nullptr));
	CHECK(device->GetDeviceRemovedReason());

	uint16_t *pixels = nullptr;
	CHECK(readback->Map(0, nullptr, (void **)&pixels));
	auto at = [&](UINT p_x, UINT p_y) {
		const uint16_t *pixel = pixels + p_y * (pitch / 2) + p_x * 4;
		return pixel[1] == 0 ? -1 : (pixel[0] != 0 ? 1 : 0); // -1: nothing drawn.
	};
	printf("CASE %s: left %d, right %d\n", name.c_str(), at(width / 4, height / 2), at(width * 3 / 4, height / 2));
	fflush(stdout);
	return 0;
}
