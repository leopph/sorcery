#pragma once

#include <vector>

#include "wand/wand.hpp"


namespace sorcery::rendering {
template<typename T>
class MappedConstantBuffer {
public:
  explicit MappedConstantBuffer(wand::GraphicsDevice& device, T const* data = nullptr);

  [[nodiscard]]
  auto GetBufferView() const -> wand::SharedDeviceHandle<wand::BufferView> const&;
  [[nodiscard]]
  auto GetData() -> T&;
  [[nodiscard]]
  auto GetData() const -> T const&;

private:
  wand::SharedDeviceHandle<wand::BufferView> buffer_view_{};
  T* ptr_{nullptr};
};


template<typename T>
class MappedConstantBufferArray {
public:
  MappedConstantBufferArray(wand::GraphicsDevice& device, std::size_t count);

  [[nodiscard]]
  auto GetData(std::size_t idx) -> T&;

  [[nodiscard]]
  auto GetBufferView(std::size_t idx) const -> wand::BufferView const&;

  [[nodiscard]]
  auto GetArraySize() const -> std::size_t;

private:
  struct Element {
    wand::SharedDeviceHandle<wand::BufferView> view;
    T* ptr{nullptr};
  };


  std::vector<Element> elements_;
};


template<typename T>
[[nodiscard]]
auto CreateConstantBuffer(wand::GraphicsDevice& device) -> wand::SharedDeviceHandle<wand::BufferView>;
}


#include "constant_buffer.inl"
