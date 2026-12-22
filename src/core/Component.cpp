#include "cyorbe/core/Component.h"

#include <cysokl/diag/Assert.h>

#include <algorithm>
#include <cstring>

namespace cyorbe {

namespace {

[[nodiscard]] bool isSameType(const std::type_info& a, const std::type_info& b) noexcept {
#if defined(_MSC_VER)
    return a == b; // compares the decorated names, which tell the anonymous namespaces of two files apart
#else
    // Compares addresses: a type seen from two shared libraries may have two. Then its name decides,
    // but for the types of anonymous namespaces, which are one per source file under one name.
    return a == b || (std::strcmp(a.name(), b.name()) == 0 && std::strstr(a.name(), "_GLOBAL__N_") == nullptr);
#endif
}

// Whether what is written through one can be read through the other.
[[nodiscard]] bool isSameComponent(const TypeInfo& a, const TypeInfo& b) noexcept {
    if (a.isTag != b.isTag || a.size != b.size || a.isTriviallyCopyable != b.isTriviallyCopyable) {
        return false;
    }
    if (a.cppType != nullptr && b.cppType != nullptr) {
        return isSameType(*a.cppType, *b.cppType);
    }
    return a.isTag || a.name == b.name; // a tag may have been added by its id, before its name was known
}

} // namespace

TypeInfo TypeInfo::makeDynamic(std::string_view name, uint32_t size, uint32_t alignment) {
    TypeInfo info{};
    info.id = stableComponentId(name);
    info.name = std::string(name);
    info.size = size;
    info.isTag = (size == 0u);
    if (info.isTag) {
        info.alignment = 1u;
    } else {
        uint32_t align = alignment == 0u ? 1u : alignment;
        // Ensure power-of-two alignment
        if ((align & (align - 1u)) != 0u) {
            uint32_t p = 1u;
            while (p < align && p < 64u) {
                p <<= 1u;
            }
            align = p;
        }
        info.alignment = align;
    }
    info.isTriviallyCopyable = true;
    info.isTriviallyDestructible = true;
    return info;
}

const TypeInfo& ComponentRegistry::registerDynamic(std::string_view name, uint32_t size, uint32_t alignment) {
    return registerTypeInfo(TypeInfo::makeDynamic(name, size, alignment));
}

const TypeInfo& ComponentRegistry::registerPairTag(ComponentId pairId, std::string_view debugName) {
    if (auto it = types_.find(pairId); it != types_.end()) {
        return it->second;
    }
    TypeInfo info{};
    info.id = pairId;
    info.name = debugName.empty() ? ("Pair#" + std::to_string(pairId)) : std::string(debugName);
    info.size = 0u;
    info.alignment = 1u;
    info.isTag = true;
    info.isTriviallyCopyable = true;
    info.isTriviallyDestructible = true;
    auto [it, inserted] = types_.emplace(pairId, std::move(info));
    return it->second;
}

const TypeInfo& ComponentRegistry::registerTypeInfo(const TypeInfo& info) {
    if (auto it = types_.find(info.id); it != types_.end()) {
        TypeInfo& known = it->second;
        if (!isSameComponent(known, info)) {
            CY_PANIC("CyOrbe: two different types are registered as the component '%s' in one world (%u and %u "
                     "bytes, the second as '%s'): give one of them its own name with "
                     "cyorbe::ComponentTraits<T>::kCustomName",
                     known.name.c_str(), known.size, info.size, info.name.c_str());
        }
        const uint32_t alignment = std::max(known.alignment, info.alignment);
        if (known.cppType == nullptr && info.cppType != nullptr) {
            known = info; // the C++ type knows more: its default value, its hash, its name
            nameToId_.emplace(info.name, info.id);
        }
        known.alignment = alignment;
        return known;
    }
    if (!info.name.empty()) {
        nameToId_.emplace(info.name, info.id);
    }
    return types_.emplace(info.id, info).first->second;
}

bool ComponentRegistry::accepts(const TypeInfo& info) const noexcept {
    const auto it = types_.find(info.id);
    return it == types_.end() || isSameComponent(it->second, info);
}

bool ComponentRegistry::isFreeFor(ComponentId id, const std::type_info& type, uint32_t size,
                                  bool isTriviallyCopyable) const noexcept {
    const auto it = types_.find(id);
    if (it == types_.end()) {
        return true;
    }
    const TypeInfo& known = it->second;
    return known.size == size && known.isTriviallyCopyable == isTriviallyCopyable &&
           (known.cppType == nullptr || isSameType(*known.cppType, type));
}

const TypeInfo* ComponentRegistry::find(ComponentId id) const noexcept {
    if (auto it = types_.find(id); it != types_.end()) {
        return &it->second;
    }
    return nullptr;
}

const TypeInfo* ComponentRegistry::findByName(std::string_view name) const noexcept {
    if (auto it = nameToId_.find(std::string(name)); it != nameToId_.end()) {
        return find(it->second);
    }
    return nullptr;
}

bool ComponentRegistry::unregisterComponent(ComponentId id) {
    const auto it = types_.find(id);
    if (it == types_.end()) {
        return false;
    }
    if (const auto named = nameToId_.find(it->second.name); named != nameToId_.end() && named->second == id) {
        nameToId_.erase(named);
    }
    std::erase_if(typeIndexToId_, [id](const auto& typed) { return typed.second == id; });
    types_.erase(it);
    return true;
}

void ComponentRegistry::clear() {
    types_.clear();
    typeIndexToId_.clear();
    nameToId_.clear();
}

} // namespace cyorbe
