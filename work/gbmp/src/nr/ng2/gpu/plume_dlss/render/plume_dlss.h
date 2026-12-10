// gbmp: what plume_vulkan.cpp includes with DLSS_ENABLED: the Vulkan extensions NVIDIA's NGX (DLSS) wants,
// enabled on the instance and device when offered (dlss.cpp asks NGX for them).
#pragma once

#include <string>
#include <unordered_set>

namespace plume {
struct VulkanDevice;
namespace DLSS {
std::unordered_set<std::string> getRequiredInstanceExtensionsVulkan();
std::unordered_set<std::string> getRequiredDeviceExtensionsVulkan(VulkanDevice* device);
}  // namespace DLSS
}  // namespace plume
