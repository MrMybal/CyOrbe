#include "cyorbe/core/Component.h"

namespace cyorbe {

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
    const ComponentId id = stableComponentId(name);
    if (auto it = types_.find(id); it != types_.end()) {
        return it->second;
    }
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

const TypeInfo& ComponentRegistry::registerTypeInfo(TypeInfo info) {
    const ComponentId id = info.id;
    if (auto it = types_.find(id); it != types_.end()) {
        return it->second;
    }
    if (!info.name.empty()) {
        nameToId_.emplace(info.name, id);
    }
    auto [it, inserted] = types_.emplace(id, std::move(info));
    return it->second;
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

void ComponentRegistry::clear() {
    types_.clear();
    typeIndexToId_.clear();
    nameToId_.clear();
}

} // namespace cyorbe
