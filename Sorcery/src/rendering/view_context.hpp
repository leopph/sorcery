#pragma once

#include <cstdint>

#include "wand/buffer_view.hpp"

#include "sorcery/observer_ptr.hpp"


namespace sorcery::rendering {
struct ViewContext {
  std::uint32_t width;
  std::uint32_t height;

  ObserverPtr<wand::BufferView> per_view_cb;
  ObserverPtr<wand::BufferView> per_frame_cb;
};
}
