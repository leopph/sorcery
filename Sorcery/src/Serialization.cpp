#include "sorcery/Serialization.hpp"

#include <cassert>
#include <string>

#include <spdlog/spdlog.h>

#include "sorcery/asset_reference.hpp"
#include "sorcery/assets/Asset.hpp"
#include "sorcery/host/app.hpp"
#include "sorcery/host/assets/asset_manager.hpp"


static_assert(
  std::endian::native == std::endian::little &&
  "Serialization and deserialization is only supported on little endian architectures!");


namespace YAML {
auto convert<sorcery::Quaternion>::encode(sorcery::Quaternion const& q) -> Node {
  Node node;
  node.SetStyle(EmitterStyle::Flow);
  node.push_back(q.w);
  node.push_back(q.x);
  node.push_back(q.y);
  node.push_back(q.z);
  return node;
}


auto convert<sorcery::Quaternion>::decode(Node const& node, sorcery::Quaternion& q) -> bool {
  if (!node.IsSequence() || node.size() != 4) {
    return false;
  }
  q.w = node[0].as<sorcery::f32>();
  q.x = node[1].as<sorcery::f32>();
  q.y = node[2].as<sorcery::f32>();
  q.z = node[3].as<sorcery::f32>();
  return true;
}


auto convert<sorcery::Guid>::encode(sorcery::Guid const& guid) -> Node {
  return Node{static_cast<std::string>(guid)};
}


auto convert<sorcery::Guid>::decode(Node const& node, sorcery::Guid& guid) -> bool {
  if (!node.IsScalar()) {
    return false;
  }
  guid = sorcery::Guid::Parse(node.as<std::string>());
  return true;
}
}


namespace sorcery {
auto ReflectionSerializeToYaml(
  Object const& obj,
  YamlSerializeContext const& ctx,
  std::function<YAML::Node(rttr::variant const&, YamlSerializeContext const&)> const& extension_func
) noexcept -> YAML::Node {
  YAML::Node ret;
  for (auto const& prop : rttr::type::get(obj).get_properties()) {
    ret[prop.get_name().to_string()] = ReflectionSerializeToYaml(prop.get_value(obj), ctx, extension_func);
  }
  return ret;
}


auto ReflectionSerializeToYaml(
  rttr::variant const& v,
  YamlSerializeContext const& ctx,
  std::function<YAML::Node(rttr::variant const&, YamlSerializeContext const&)> const& extension_func
) noexcept -> YAML::Node {
  auto const variant_type{v.get_type()};

  if (variant_type == rttr::type::get<bool>()) {
    return YAML::Node{v.get_value<bool>()};
  }

  if (variant_type == rttr::type::get<char>()) {
    return YAML::Node{v.get_value<char>()};
  }

  if (variant_type == rttr::type::get<signed char>()) {
    return YAML::Node{v.get_value<signed char>()};
  }

  if (variant_type == rttr::type::get<unsigned char>()) {
    return YAML::Node{v.get_value<unsigned char>()};
  }

  if (variant_type == rttr::type::get<short>()) {
    return YAML::Node{v.get_value<short>()};
  }

  if (variant_type == rttr::type::get<unsigned short>()) {
    return YAML::Node{v.get_value<unsigned short>()};
  }

  if (variant_type == rttr::type::get<int>()) {
    return YAML::Node{v.get_value<int>()};
  }

  if (variant_type == rttr::type::get<unsigned>()) {
    return YAML::Node{v.get_value<unsigned>()};
  }

  if (variant_type == rttr::type::get<long>()) {
    return YAML::Node{v.get_value<long>()};
  }

  if (variant_type == rttr::type::get<unsigned long>()) {
    return YAML::Node{v.get_value<unsigned long>()};
  }

  if (variant_type == rttr::type::get<long long>()) {
    return YAML::Node{v.get_value<long long>()};
  }

  if (variant_type == rttr::type::get<unsigned long long>()) {
    return YAML::Node{v.get_value<unsigned long long>()};
  }

  if (variant_type == rttr::type::get<float>()) {
    return YAML::Node{v.get_value<float>()};
  }

  if (variant_type == rttr::type::get<double>()) {
    return YAML::Node{v.get_value<double>()};
  }

  if (variant_type == rttr::type::get<long double>()) {
    return YAML::Node{v.get_value<long double>()};
  }

  if (variant_type == rttr::type::get<std::string>()) {
    return YAML::Node{v.get_value<std::string>()};
  }

  if (variant_type.is_enumeration()) {
    auto const enumeration = variant_type.get_enumeration();
    auto const str_value = enumeration.value_to_name(v).to_string();
    assert(!str_value.empty() && "Failed to serialize enum: value name not defined!");
    return ReflectionSerializeToYaml(rttr::variant{str_value}, ctx, extension_func);
  }

  // T*, ObserverPtr<T>, etc.
  if (variant_type.is_pointer() || (variant_type.is_wrapper() && variant_type.get_wrapped_type().is_pointer())) {
    // std::remove_pointer<T>
    auto const ptr_type = variant_type.is_pointer() ? variant_type : variant_type.get_wrapped_type();

    // T*{}, ObserverPtr<T>::get()
    auto const ptr_value = variant_type.is_pointer() ? v : v.extract_wrapped_value();

    // std::remove_cv<T>
    auto const raw_type = ptr_type.get_raw_type();

    // std::derived_from<T, Asset>
    if (raw_type.is_derived_from(rttr::type::get<Asset>())) {
      // if the original type is a wrapper, we extract the pointer here
      auto const asset = ptr_value.get_value<Asset*>();
      auto const asset_id = asset ? asset->GetAssetId() : AssetId::Invalid();

      switch (ctx.asset_ref_serialization) {
        case AssetRefSerialization::kGlobal:
          return SerializeGlobalAssetId(asset_id);
        case AssetRefSerialization::kLocal:
          return SerializeLocalAssetId(asset_id.GetIdInFile());
      }

      assert(false && "Unhandled AssetRefSerialization value.");
      return {};
    }

    if (extension_func) {
      return extension_func(ptr_value, ctx);
    }

    auto const type_name = variant_type.get_name();
    spdlog::debug("Failed to serialize pointer: unhandled type {}.",
      std::string_view{type_name.data(), type_name.size()});
    return {};
  }

  if (v.is_sequential_container()) {
    auto const container{v.create_sequential_view()};
    assert(container.is_valid());

    YAML::Node node;

    for (auto const& elem : container) {
      auto const value{elem.extract_wrapped_value()};
      assert(value.is_valid());
      node.push_back(ReflectionSerializeToYaml(value, ctx, extension_func));
    }

    return node;
  }

  if (v.is_associative_container()) {
    spdlog::debug("Associative containers are not supported by reflection serialization. Skipping property.");
    return {};
  }

  if (variant_type.is_class()) {
    YAML::Node node;

    for (auto const& prop : variant_type.get_properties()) {
      auto const value{prop.get_value(v)};
      assert(value.is_valid());
      node[prop.get_name().to_string()] = ReflectionSerializeToYaml(value, ctx, extension_func);
    }

    return node;
  }

  if (variant_type.is_wrapper() && variant_type.get_wrapped_type().is_class()) {
    YAML::Node node;

    for (auto const& prop : variant_type.get_wrapped_type().get_properties()) {
      auto const value{prop.get_value(v)};
      assert(value.is_valid());
      node[prop.get_name().to_string()] = ReflectionSerializeToYaml(value, ctx, extension_func);
    }

    return node;
  }

  if (extension_func) {
    return extension_func(v, ctx);
  }

  return {};
}


auto ReflectionDeserializeFromYaml(
  YAML::Node const& node,
  Object& obj,
  YamlDeserializeContext const& ctx,
  std::function<void(YAML::Node const&, rttr::variant&, YamlDeserializeContext const&)> const& extension_func
) noexcept -> void {
  for (auto const& prop : rttr::type::get(obj).get_properties()) {
    auto value{prop.get_value(obj)};
    assert(value.is_valid());
    ReflectionDeserializeFromYaml(node[prop.get_name().to_string()], value, ctx, extension_func);
    assert(value.is_valid());
    [[maybe_unused]] auto const success{prop.set_value(obj, value)};
    assert(success);
  }
}


auto ReflectionDeserializeFromYaml(
  YAML::Node const& node,
  rttr::variant& v,
  YamlDeserializeContext const& ctx,
  std::function<void(YAML::Node const&, rttr::variant&, YamlDeserializeContext const&)> const& extension_func
) noexcept -> void {
  if (!node.IsDefined() || node.IsNull()) {
    return;
  }

  auto const variant_type{v.get_type()};

  if (!variant_type.is_valid()) {
    return;
  }

  if (variant_type == rttr::type::get<bool>()) {
    try {
      v = node.as<bool>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<char>()) {
    try {
      v = node.as<char>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<signed char>()) {
    try {
      v = node.as<signed char>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<unsigned char>()) {
    try {
      v = node.as<unsigned char>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<short>()) {
    try {
      v = node.as<short>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<unsigned short>()) {
    try {
      v = node.as<unsigned short>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<int>()) {
    try {
      v = node.as<int>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<unsigned>()) {
    try {
      v = node.as<unsigned>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<long>()) {
    try {
      v = node.as<long>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<unsigned long>()) {
    try {
      v = node.as<unsigned long>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<long long>()) {
    try {
      v = node.as<long long>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<unsigned long long>()) {
    try {
      v = node.as<unsigned long long>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<float>()) {
    try {
      v = node.as<float>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<double>()) {
    try {
      v = node.as<double>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<long double>()) {
    try {
      v = node.as<long double>();
    } catch (...) {}
    return;
  }

  if (variant_type == rttr::type::get<std::string>()) {
    try {
      v = node.as<std::string>();
    } catch (...) {}
    return;
  }

  if (variant_type.is_enumeration()) {
    auto const enumeration = variant_type.get_enumeration();
    assert(enumeration.is_valid());
    rttr::variant str_value{std::string{}};
    ReflectionDeserializeFromYaml(node, str_value, ctx, extension_func);
    assert(str_value.is_valid());

    auto const name = str_value.to_string();

    if (auto const value = enumeration.name_to_value(name); value.is_valid()) {
      v = value;
    } else {
      auto const type_name = enumeration.get_name();
      spdlog::warn("Failed to deserialize enum: {} has no value named \"{}\". Keeping the current value.",
        std::string_view{type_name.data(), type_name.size()}, name);
    }

    return;
  }

  // T*, ObserverPtr<T>, etc.
  if (variant_type.is_pointer() || (variant_type.is_wrapper() && variant_type.get_wrapped_type().is_pointer())) {
    // std::remove_pointer<T>
    auto const ptr_type = variant_type.is_pointer() ? variant_type : variant_type.get_wrapped_type();

    // std::remove_cv<T>
    auto const raw_type = ptr_type.get_raw_type();

    // std::derived_from<T, Asset>
    if (raw_type.is_derived_from(rttr::type::get<Asset>())) {
      auto const asset_id = DeserializeAssetId(node, ctx);

      if (asset_id->IsValid()) {
        auto const asset = App::Instance().GetAssetManager().Resolve(*asset_id);

        if (asset) {
          auto asset_var = rttr::variant{asset};

          // dynamic_cast<T*>(asset)
          if (asset_var.convert(ptr_type)) {
            // if the original type is a wrapper, we wrap the pointer here
            if (asset_var.convert(variant_type)) {
              v = std::move(asset_var);
            }
          }
        }
      }

      return;
    }

    if (extension_func) {
      // T*{}, ObserverPtr<T>::get()
      auto ptr_value = variant_type.is_pointer() ? v : v.extract_wrapped_value();

      extension_func(node, ptr_value, ctx);

      if (ptr_value.convert(variant_type)) {
        v = std::move(ptr_value);
      }

      return;
    }

    auto const type_name = variant_type.get_name();
    spdlog::debug("Failed to deserialize pointer: unhandled type {}.",
      std::string_view{type_name.data(), type_name.size()});
    return;
  }

  if (v.is_sequential_container()) {
    auto container{v.create_sequential_view()};
    assert(container.is_valid());

    if (container.is_dynamic()) {
      [[maybe_unused]] auto const success{container.set_size(node.size())};
      assert(success);
    }

    for (std::size_t i{0}; i < node.size() && i < container.get_size(); i++) {
      auto value{container.get_value(i).extract_wrapped_value()};
      assert(value.is_valid());
      ReflectionDeserializeFromYaml(node[i], value, ctx, extension_func);
      assert(value.is_valid());
      [[maybe_unused]] auto const success{container.set_value(i, value)};
      assert(success);
    }

    return;
  }

  if (v.is_associative_container()) {
    spdlog::debug("Associative containers are not supported by reflection deserialization. Skipping property.");
    return;
  }

  if (variant_type.is_class()) {
    // Looking up a key in a scalar would throw.
    if (node.IsScalar()) {
      return;
    }

    for (auto const& prop : variant_type.get_properties()) {
      auto value{prop.get_value(v)};
      assert(value.is_valid());
      ReflectionDeserializeFromYaml(node[prop.get_name().to_string()], value, ctx, extension_func);
      assert(value.is_valid());
      [[maybe_unused]] auto const success{prop.set_value(v, value)};
      assert(success);
    }

    return;
  }

  if (variant_type.is_wrapper() && variant_type.get_wrapped_type().is_class()) {
    for (auto const& prop : variant_type.get_wrapped_type().get_properties()) {
      auto value{prop.get_value(v)};
      assert(value.is_valid());
      ReflectionDeserializeFromYaml(node[prop.get_name().to_string()], value, ctx, extension_func);
      assert(value.is_valid());
      [[maybe_unused]] auto const success{prop.set_value(v, value)};
      assert(success);
    }

    return;
  }

  if (extension_func) {
    extension_func(node, v, ctx);
  }
}


auto ReflectionDeserializeFromYaml(
  YAML::Node const& node,
  rttr::variant&& v,
  YamlDeserializeContext const& ctx,
  std::function<void(YAML::Node const&, rttr::variant&, YamlDeserializeContext const&)> const& extension_func
) noexcept -> void {
  ReflectionDeserializeFromYaml(node, v, ctx, extension_func);
}


auto SerializeToBinary(std::string_view const sv, std::vector<std::byte>& bytes) noexcept -> void {
  SerializeToBinary(std::size(sv), bytes);

  if (!sv.empty()) {
    auto const sizeBeforeChars{std::size(bytes)};
    bytes.resize(sizeBeforeChars + std::size(sv));
    std::memcpy(&bytes[sizeBeforeChars], sv.data(), std::size(sv));
  }
}


auto DeserializeFromBinary(std::span<std::byte const> const bytes, std::string& str) noexcept -> bool {
  if (std::size(bytes) < 8) {
    return false;
  }

  std::uint64_t len;
  if (!DeserializeFromBinary(bytes, len)) {
    return false;
  }

  if (std::size(bytes) - 8 < len) {
    return false;
  }

  if (len == 0) {
    str.clear();
    return true;
  }

  str.resize(len);

  std::memcpy(str.data(), bytes.subspan(8).data(), len);
  return true;
}
}
