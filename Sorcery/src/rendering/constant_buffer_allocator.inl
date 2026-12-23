#pragma once

namespace sorcery::rendering {
template<typename T>
ConstantBufferAllocator<T>::ConstantBufferAllocator(wand::GraphicsDevice& device) :
  device_{&device} {}


template<typename T> auto ConstantBufferAllocator<T>::Allocate() -> Allocation {
  if (cursor_.elem_idx == kElementsPerArray) {
    cursor_.elem_idx = 0;
    ++cursor_.array_idx;
  }

  if (cursor_.array_idx == arrays_.size()) {
    arrays_.emplace_back(*device_, kElementsPerArray);
  }

  auto const ret = Allocation{
    .data = &arrays_[cursor_.array_idx].GetData(cursor_.elem_idx),
    .view = &arrays_[cursor_.array_idx].GetBufferView(cursor_.elem_idx)
  };

  ++cursor_.elem_idx;

  return ret;
}


template<typename T> auto ConstantBufferAllocator<T>::Reset() -> void {
  cursor_ = {.array_idx = 0, .elem_idx = 0};
}
}
