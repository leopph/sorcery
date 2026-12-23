#pragma once

#include <cassert>
#include <cstddef>

#include "sorcery/util.hpp"


namespace sorcery::rendering {
constexpr static auto kConstantBufferSizeRounding = 256;


template<typename T>
MappedConstantBuffer<T>::MappedConstantBuffer(wand::GraphicsDevice& device, T const* data) {
  auto const size = static_cast<UINT>(RoundToNextMultiple(sizeof(T), kConstantBufferSizeRounding));
  buffer_view_ = CreateBufferWithView(device, wand::BufferDesc{
    .size = size,
    .usage = wand::BufferUsage::kConstantBuffer
  }, wand::BufferViewDesc{
    .region = {
      .offset = 0,
      .size = size,
      .stride = 0
    },
    .usage = wand::BufferViewUsage::kConstantBuffer
  }, wand::CpuAccess::kWrite);

  ptr_ = static_cast<T*>(buffer_view_->GetBuffer()->Map());

  if (data) {
    *ptr_ = *data;
  }
}


template<typename T>
auto MappedConstantBuffer<T>::GetBufferView() const -> wand::SharedDeviceHandle<wand::BufferView> const& {
  return buffer_view_;
}


template<typename T>
auto MappedConstantBuffer<T>::GetData() -> T& {
  return *ptr_;
}


template<typename T>
auto MappedConstantBuffer<T>::GetData() const -> T const& {
  return *ptr_;
}


template<typename T>
MappedConstantBufferArray<T>::MappedConstantBufferArray(wand::GraphicsDevice& device, std::size_t const count) {
  auto const element_size = static_cast<UINT>(RoundToNextMultiple(sizeof(T), kConstantBufferSizeRounding));
  auto const buffer = device.CreateBuffer({
    .size = count * element_size,
    .usage = wand::BufferUsage::kConstantBuffer
  }, wand::CpuAccess::kWrite);

  auto const mapped = static_cast<std::byte*>(buffer->Map());
  elements_.resize(count);

  for (auto i = 0uz; i < count; ++i) {
    auto& elem = elements_[i];

    elem.view = device.CreateBufferView({
      .region = {
        .offset = i * element_size,
        .size = element_size,
        .stride = 0
      },
      .usage = wand::BufferViewUsage::kConstantBuffer
    }, buffer);

    elem.ptr = reinterpret_cast<T*>(mapped + i * element_size);
  }
}


template<typename T> auto MappedConstantBufferArray<T>::GetData(std::size_t idx) -> T& {
  assert(idx < elements_.size() && "Index out of range!");
  return *elements_[idx].ptr;
}


template<typename T>
auto MappedConstantBufferArray<T>::GetBufferView(std::size_t const idx) const -> wand::BufferView const& {
  assert(idx < elements_.size() && "Index out of range!");
  return *elements_[idx].view;
}


template<typename T> auto MappedConstantBufferArray<T>::GetArraySize() const -> std::size_t {
  return elements_.size();
}


template<typename T>
auto CreateConstantBuffer(wand::GraphicsDevice& device) -> wand::SharedDeviceHandle<wand::BufferView> {
  auto const size = static_cast<UINT>(RoundToNextMultiple(sizeof(T), kConstantBufferSizeRounding));

  return CreateBufferWithView(device, wand::BufferDesc{
    .size = size,
    .usage = wand::BufferUsage::kConstantBuffer | wand::BufferUsage::kCopyDestination
  }, wand::BufferViewDesc{
    .region = {
      .offset = 0,
      .size = size,
      .stride = 0
    },
    .usage = wand::BufferViewUsage::kConstantBuffer
  }, wand::CpuAccess::kNone);
}
}
