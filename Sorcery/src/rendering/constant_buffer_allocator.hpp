#pragma once

#include <cstddef>
#include <vector>

#include <wand/wand.hpp>

#include "rendering/constant_buffer.hpp"
#include "sorcery/util.hpp"


namespace sorcery::rendering {
template<typename T>
class ConstantBufferAllocator {
public:
  struct Allocation {
    T* data;
    wand::BufferView const* view;
  };


  explicit
  ConstantBufferAllocator(wand::GraphicsDevice& device);

  [[nodiscard]]
  auto Allocate() -> Allocation;

  auto Reset() -> void;

private:
  struct Cursor {
    std::size_t array_idx;
    std::size_t elem_idx;
  };


  wand::GraphicsDevice* device_;
  std::vector<MappedConstantBufferArray<T>> arrays_;
  Cursor cursor_{.array_idx = 0, .elem_idx = 0};

  static auto constexpr kArrayElementSize = RoundToNextMultiple(sizeof(T), 256uz);
  static auto constexpr kElementsPerArray = 64uz * 1024uz / kArrayElementSize;
};
}


#include "rendering/constant_buffer_allocator.inl"
