#pragma once

#include "wand/wand.hpp"

#include "rendering/shaders/shader_interop.h"


namespace sorcery::rendering {
inline CD3DX12_DEPTH_STENCIL_DESC1 const kDepthStencilWrite{
  TRUE, D3D12_DEPTH_WRITE_MASK_ALL,
#ifdef REVERSE_Z
  D3D12_COMPARISON_FUNC_GREATER_EQUAL,
#else
  D3D12_COMPARISON_FUNC_LESS_EQUAL,
#endif
  FALSE, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, FALSE
};

inline CD3DX12_DEPTH_STENCIL_DESC1 const kDepthStencilReadNotEqual{
  TRUE, D3D12_DEPTH_WRITE_MASK_ZERO, D3D12_COMPARISON_FUNC_NOT_EQUAL, FALSE, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
  FALSE
};

inline CD3DX12_DEPTH_STENCIL_DESC1 const kDepthStencilDisabled{
  FALSE, D3D12_DEPTH_WRITE_MASK_ZERO, D3D12_COMPARISON_FUNC_NONE, FALSE, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, FALSE
};
}
