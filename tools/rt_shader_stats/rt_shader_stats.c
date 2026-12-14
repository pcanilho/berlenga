// This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
// Compiles one ray tracing pipeline from SPIR-V files on any Vulkan device and prints each group's stack size;
// with RADV_DEBUG=shaderstats the driver prints per-stage registers and spills (tools/rt_shader_stats/run.sh).
// usage: rt_shader_stats rgen RGEN.spv miss MISS.spv hit CHIT.spv AHIT.spv|- [hit ...] [call CALL.spv ...]
//    or: rt_shader_stats comp COMP.spv (one compute pipeline)
// RT_DEPTH sets maxPipelineRayRecursionDepth (default 2, as the engine).
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spirv_reflect.h"

static PFN_vkGetInstanceProcAddr gipa;
#define IF(n) PFN_##n n = (PFN_##n)gipa(inst, #n)
#define DF(n) PFN_##n n = (PFN_##n)vkGetDeviceProcAddr(dev, #n)

typedef struct { void *code; size_t size; VkShaderStageFlagBits stage; SpvReflectShaderModule refl; } Mod;

static Mod load(const char *path, VkShaderStageFlagBits stage) {
	Mod m = {0};
	FILE *f = fopen(path, "rb");
	if (!f) { fprintf(stderr, "open %s\n", path); exit(1); }
	fseek(f, 0, SEEK_END); m.size = ftell(f); fseek(f, 0, SEEK_SET);
	m.code = malloc(m.size); fread(m.code, 1, m.size, f); fclose(f);
	m.stage = stage;
	if (spvReflectCreateShaderModule(m.size, m.code, &m.refl) != SPV_REFLECT_RESULT_SUCCESS) { fprintf(stderr, "reflect %s\n", path); exit(1); }
	return m;
}

#define MAXB 256
typedef struct { int used; VkDescriptorType type; uint32_t count; } B;

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	void *lib = dlopen("libvulkan.so.1", RTLD_NOW);
	gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
	VkInstance inst = 0;
	PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
	VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, 0, "rtstat", 1, "rtstat", 1, VK_API_VERSION_1_3 };
	VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, 0, 0, &ai };
	if (vkCreateInstance(&ici, 0, &inst)) { fprintf(stderr, "instance\n"); return 1; }
	IF(vkEnumeratePhysicalDevices); IF(vkCreateDevice); IF(vkGetDeviceProcAddr); IF(vkGetPhysicalDeviceFeatures2); IF(vkGetPhysicalDeviceProperties);
	uint32_t n = 1; VkPhysicalDevice pd; vkEnumeratePhysicalDevices(inst, &n, &pd);
	if (!n) { fprintf(stderr, "no device\n"); return 1; }
	VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(pd, &props);
	fprintf(stderr, "device: %s\n", props.deviceName);

	// Enable every feature the device has.
	VkPhysicalDeviceRayTracingPipelineFeaturesKHR rtp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR };
	VkPhysicalDeviceAccelerationStructureFeaturesKHR asf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rtp };
	VkPhysicalDeviceRayQueryFeaturesKHR rq = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, &asf };
	VkPhysicalDeviceVulkan13Features v13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &rq };
	VkPhysicalDeviceVulkan12Features v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13 };
	VkPhysicalDeviceVulkan11Features v11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12 };
	VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11 };
	vkGetPhysicalDeviceFeatures2(pd, &f2);
	const char *exts[] = { "VK_KHR_ray_tracing_pipeline", "VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations", "VK_KHR_pipeline_library" };
	float prio = 1;
	VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, 0, 0, 0, 1, &prio };
	VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2, 0, 1, &qci, 0, 0, 5, exts, 0 };
	VkDevice dev;
	if (vkCreateDevice(pd, &dci, 0, &dev)) { fprintf(stderr, "device create\n"); return 1; }
	DF(vkCreateShaderModule); DF(vkCreateDescriptorSetLayout); DF(vkCreatePipelineLayout); DF(vkCreateRayTracingPipelinesKHR); DF(vkGetRayTracingShaderGroupStackSizeKHR);

	// Parse args.
	Mod mods[64]; int nm = 0;
	VkRayTracingShaderGroupCreateInfoKHR groups[64]; int ng = 0;
	const char *mode = "";
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "comp")) {
			mods[nm++] = load(argv[++i], VK_SHADER_STAGE_COMPUTE_BIT);
		} else if (!strcmp(argv[i], "rgen") || !strcmp(argv[i], "miss") || !strcmp(argv[i], "call")) {
			VkShaderStageFlagBits st = !strcmp(argv[i], "rgen") ? VK_SHADER_STAGE_RAYGEN_BIT_KHR : !strcmp(argv[i], "miss") ? VK_SHADER_STAGE_MISS_BIT_KHR : VK_SHADER_STAGE_CALLABLE_BIT_KHR;
			mods[nm] = load(argv[++i], st);
			VkRayTracingShaderGroupCreateInfoKHR g = { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, 0, VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR, nm, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR };
			groups[ng++] = g; nm++;
		} else if (!strcmp(argv[i], "hit")) {
			VkRayTracingShaderGroupCreateInfoKHR g = { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, 0, VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR };
			mods[nm] = load(argv[++i], VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR); g.closestHitShader = nm++;
			if (strcmp(argv[i + 1], "-")) { mods[nm] = load(argv[i + 1], VK_SHADER_STAGE_ANY_HIT_BIT_KHR); g.anyHitShader = nm++; }
			i++;
			groups[ng++] = g;
		}
	}
	(void)mode;
	// Union of descriptor bindings and push constants.
	B sets[8][MAXB]; memset(sets, 0, sizeof(sets)); uint32_t pc = 0;
	VkShaderStageFlags all = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_ANY_HIT_BIT_KHR | VK_SHADER_STAGE_CALLABLE_BIT_KHR | VK_SHADER_STAGE_INTERSECTION_BIT_KHR;
	int maxset = -1;
	for (int m = 0; m < nm; m++) {
		uint32_t c = 0; spvReflectEnumerateDescriptorBindings(&mods[m].refl, &c, NULL);
		SpvReflectDescriptorBinding **bs = malloc(sizeof(void *) * c); spvReflectEnumerateDescriptorBindings(&mods[m].refl, &c, bs);
		for (uint32_t k = 0; k < c; k++) {
			B *b = &sets[bs[k]->set][bs[k]->binding];
			uint32_t cnt = bs[k]->count ? bs[k]->count : 1024;
			b->used = 1; b->type = (VkDescriptorType)bs[k]->descriptor_type; if (cnt > b->count) b->count = cnt;
			if ((int)bs[k]->set > maxset) maxset = bs[k]->set;
		}
		uint32_t pcc = 0; spvReflectEnumeratePushConstantBlocks(&mods[m].refl, &pcc, NULL);
		if (pcc) { SpvReflectBlockVariable *pb[4]; spvReflectEnumeratePushConstantBlocks(&mods[m].refl, &pcc, pb); if (pb[0]->offset + pb[0]->size > pc) pc = pb[0]->offset + pb[0]->size; }
	}
	VkDescriptorSetLayout dsl[8];
	for (int s = 0; s <= maxset; s++) {
		VkDescriptorSetLayoutBinding lb[MAXB]; VkDescriptorBindingFlags fl[MAXB]; int nb = 0;
		for (int b = 0; b < MAXB; b++) if (sets[s][b].used) {
			VkDescriptorSetLayoutBinding x = { b, sets[s][b].type, sets[s][b].count, all, 0 }; fl[nb] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT; lb[nb++] = x; }
		VkDescriptorSetLayoutBindingFlagsCreateInfo bf = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, 0, nb, fl };
		VkDescriptorSetLayoutCreateInfo lci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bf, 0, nb, lb };
		if (vkCreateDescriptorSetLayout(dev, &lci, 0, &dsl[s])) { fprintf(stderr, "dsl %d\n", s); return 1; }
	}
	VkPushConstantRange pcr = { all, 0, pc };
	VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, 0, 0, maxset + 1, dsl, pc ? 1 : 0, &pcr };
	VkPipelineLayout pl; if (vkCreatePipelineLayout(dev, &plci, 0, &pl)) { fprintf(stderr, "layout\n"); return 1; }
	VkPipelineShaderStageCreateInfo st[64];
	for (int m = 0; m < nm; m++) {
		VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, mods[m].size, mods[m].code };
		VkShaderModule sm; if (vkCreateShaderModule(dev, &smci, 0, &sm)) { fprintf(stderr, "module %d\n", m); return 1; }
		VkPipelineShaderStageCreateInfo s = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, mods[m].stage, sm, mods[m].refl.entry_point_name, 0 };
		st[m] = s;
	}
	if (nm == 1 && mods[0].stage == VK_SHADER_STAGE_COMPUTE_BIT) {
		DF(vkCreateComputePipelines);
		VkComputePipelineCreateInfo cci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, 0, 0, st[0], pl, 0, -1 };
		VkPipeline cp;
		VkResult cr = vkCreateComputePipelines(dev, 0, 1, &cci, 0, &cp);
		if (cr) { fprintf(stderr, "compute pipeline %d\n", cr); return 1; }
		return 0;
	}
	uint32_t depth = getenv("RT_DEPTH") ? atoi(getenv("RT_DEPTH")) : 2;
	VkRayTracingPipelineCreateInfoKHR rci = { VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR, 0, 0, nm, st, ng, groups, depth, 0, 0, 0, pl, 0, -1 };
	VkPipeline pipe;
	VkResult r = vkCreateRayTracingPipelinesKHR(dev, 0, 0, 1, &rci, 0, &pipe);
	if (r) { fprintf(stderr, "pipeline %d\n", r); return 1; }
	const char *gs[] = { "general", "closest", "any", "intersection" };
	for (int g = 0; g < ng; g++) {
		VkShaderGroupShaderKHR w[] = { VK_SHADER_GROUP_SHADER_GENERAL_KHR, VK_SHADER_GROUP_SHADER_CLOSEST_HIT_KHR, VK_SHADER_GROUP_SHADER_ANY_HIT_KHR };
		int general = groups[g].type == VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
		for (int k = general ? 0 : 1; k < (general ? 1 : 3); k++) {
			if (k == 2 && groups[g].anyHitShader == VK_SHADER_UNUSED_KHR) continue;
			VkDeviceSize s = vkGetRayTracingShaderGroupStackSizeKHR(dev, pipe, g, w[k]);
			if (s && s != (VkDeviceSize)-1) printf("STACK group %d %s %llu\n", g, gs[k], (unsigned long long)s);
		}
	}
	return 0;
}
