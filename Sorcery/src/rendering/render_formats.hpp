#pragma once

#include "wand/wand.hpp"


namespace sorcery::rendering {
auto constexpr kStandardColorBufferFormat{DXGI_FORMAT_R11G11B10_FLOAT};
auto constexpr kPreciseColorBufferFormat{DXGI_FORMAT_R16G16B16A16_FLOAT};
auto constexpr kDepthFormat{DXGI_FORMAT_D32_FLOAT};
auto constexpr kSdrTargetFormat{DXGI_FORMAT_R8G8B8A8_UNORM};
auto constexpr kNormalBufferFormat{DXGI_FORMAT_R8G8B8A8_SNORM};
auto constexpr kGbuffer0Format{DXGI_FORMAT_R8G8B8A8_UNORM};
auto constexpr kGbuffer1Format{DXGI_FORMAT_R16G16_FLOAT};
auto constexpr kGbuffer2Format{DXGI_FORMAT_R8G8_UNORM};
auto constexpr kGbuffer3Format{DXGI_FORMAT_R11G11B10_FLOAT};
auto constexpr kVelocityFormat{DXGI_FORMAT_R16G16_FLOAT};
auto constexpr kIrradianceMapFormat{DXGI_FORMAT_R16G16B16A16_FLOAT};
auto constexpr kPrefilteredEnvMapFormat{DXGI_FORMAT_R16G16B16A16_FLOAT};
auto constexpr kBrdfIntegrationMapFormat{DXGI_FORMAT_R16G16_FLOAT};
auto constexpr kTaaHistoryFormat{DXGI_FORMAT_R16G16B16A16_FLOAT};
}
