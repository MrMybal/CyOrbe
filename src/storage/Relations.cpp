#include "cyorbe/storage/Relations.h"

#include <algorithm>

namespace cyorbe {

RelationStore::RelationStore() {
    registerRelation(kRelationChildOf, RelationPolicy{
        "cyorbe.ChildOf",
        OnDeleteTarget::Cascade,
        true,  // exclusive: single parent
        false  // non-fragmenting: avoids archetype explosion on 100k-node trees
    });
    registerRelation(kRelationInstanceOf, RelationPolicy{
        "cyorbe.InstanceOf",
        OnDeleteTarget::Remove,
        true,  // exclusive: single prefab source
        false  // non-fragmenting: keeps instances grouped by component layout
    });
    registerRelation(kRelationInSector, RelationPolicy{
        "cyorbe.InSector",
        OnDeleteTarget::Remove,
        true,  // exclusive: single LWC sector
        true   // fragmenting: chunks partitioned directly by sector!
    });
    registerRelation(kRelationInLocalGrid, RelationPolicy{
        "cyorbe.InLocalGrid",
        OnDeleteTarget::Remove,
        true,  // exclusive: single local physics grid
        true   // fragmenting: chunks partitioned directly by local grid!
    });
}

void RelationStore::clear() {
    forward_.clear();
    reverse_.clear();
    outgoingRelations_.clear();
    incomingRelations_.clear();
    ++hierarchyVersion_;
}

void RelationStore::registerRelation(RelationId id, RelationPolicy policy) {
    policies_[id] = std::move(policy);
}

const RelationPolicy& RelationStore::policy(RelationId id) const noexcept {
    if (auto it = policies_.find(id); it != policies_.end()) {
        return it->second;
    }
    return defaultPolicy_;
}

bool RelationStore::add(EntityId source, RelationId rel, EntityId target, EntityId& outReplacedTarget) {
    outReplacedTarget = EntityId::null();
    if (!source.isValid() || !target.isValid() || rel == kInvalidRelationId) {
        return false;
    }

    const auto& pol = policy(rel);
    const Key fwdKey{source.index(), rel};
    auto& targetsVec = forward_[fwdKey];

    // Check if already present
    for (EntityId existing : targetsVec) {
        if (existing.identityKey() == target.identityKey()) {
            return false;
        }
    }

    // If exclusive and already has a target, detach previous target from reverse index
    if (pol.exclusive && !targetsVec.empty()) {
        outReplacedTarget = targetsVec.front();
        const Key oldRevKey{outReplacedTarget.index(), rel};
        if (auto revIt = reverse_.find(oldRevKey); revIt != reverse_.end()) {
            auto& srcs = revIt->second;
            srcs.erase(std::remove_if(srcs.begin(), srcs.end(),
                                      [source](EntityId e) { return e.index() == source.index(); }),
                       srcs.end());
            if (srcs.empty()) {
                reverse_.erase(revIt);
            }
        }
        targetsVec.clear();
    }

    targetsVec.push_back(target);

    // Track relation id in outgoingRelations_
    auto& outRels = outgoingRelations_[source.index()];
    if (std::find(outRels.begin(), outRels.end(), rel) == outRels.end()) {
        outRels.push_back(rel);
    }

    // Add reverse edge (target -> source)
    const Key revKey{target.index(), rel};
    auto& revVec = reverse_[revKey];
    revVec.push_back(source);

    auto& inRels = incomingRelations_[target.index()];
    if (std::find(inRels.begin(), inRels.end(), rel) == inRels.end()) {
        inRels.push_back(rel);
    }

    if (rel == kRelationChildOf) {
        ++hierarchyVersion_;
    }
    return true;
}

bool RelationStore::remove(EntityId source, RelationId rel, EntityId target) {
    const Key fwdKey{source.index(), rel};
    auto fwdIt = forward_.find(fwdKey);
    if (fwdIt == forward_.end()) {
        return false;
    }

    auto& targetsVec = fwdIt->second;
    const auto oldSize = targetsVec.size();
    targetsVec.erase(std::remove_if(targetsVec.begin(), targetsVec.end(),
                                    [target](EntityId e) { return e.index() == target.index(); }),
                     targetsVec.end());
    if (targetsVec.size() == oldSize) {
        return false;
    }
    if (targetsVec.empty()) {
        forward_.erase(fwdIt);
    }

    const Key revKey{target.index(), rel};
    if (auto revIt = reverse_.find(revKey); revIt != reverse_.end()) {
        auto& srcs = revIt->second;
        srcs.erase(std::remove_if(srcs.begin(), srcs.end(),
                                  [source](EntityId e) { return e.index() == source.index(); }),
                   srcs.end());
        if (srcs.empty()) {
            reverse_.erase(revIt);
        }
    }

    if (rel == kRelationChildOf) {
        ++hierarchyVersion_;
    }
    return true;
}

bool RelationStore::has(EntityId source, RelationId rel, EntityId target) const noexcept {
    const Key fwdKey{source.index(), rel};
    auto it = forward_.find(fwdKey);
    if (it == forward_.end()) {
        return false;
    }
    for (EntityId e : it->second) {
        if (e.identityKey() == target.identityKey()) {
            return true;
        }
    }
    return false;
}

EntityId RelationStore::firstTarget(EntityId source, RelationId rel) const noexcept {
    const Key fwdKey{source.index(), rel};
    auto it = forward_.find(fwdKey);
    if (it == forward_.end() || it->second.empty()) {
        return EntityId::null();
    }
    return it->second.front();
}

std::span<const EntityId> RelationStore::targets(EntityId source, RelationId rel) const noexcept {
    const Key fwdKey{source.index(), rel};
    if (auto it = forward_.find(fwdKey); it != forward_.end()) {
        return it->second;
    }
    return {};
}

std::span<const EntityId> RelationStore::sources(RelationId rel, EntityId target) const noexcept {
    const Key revKey{target.index(), rel};
    if (auto it = reverse_.find(revKey); it != reverse_.end()) {
        return it->second;
    }
    return {};
}

std::vector<Pair> RelationStore::allOutgoing(EntityId source) const {
    std::vector<Pair> result;
    auto it = outgoingRelations_.find(source.index());
    if (it == outgoingRelations_.end()) {
        return result;
    }
    for (RelationId rel : it->second) {
        const Key fwdKey{source.index(), rel};
        if (auto fit = forward_.find(fwdKey); fit != forward_.end()) {
            for (EntityId tgt : fit->second) {
                result.push_back(Pair{rel, tgt});
            }
        }
    }
    return result;
}

std::vector<RelationStore::IncomingEdge> RelationStore::allIncoming(EntityId target) const {
    std::vector<IncomingEdge> result;
    auto it = incomingRelations_.find(target.index());
    if (it == incomingRelations_.end()) {
        return result;
    }
    for (RelationId rel : it->second) {
        const Key revKey{target.index(), rel};
        if (auto rit = reverse_.find(revKey); rit != reverse_.end()) {
            for (EntityId src : rit->second) {
                result.push_back(IncomingEdge{rel, src});
            }
        }
    }
    return result;
}

void RelationStore::clearOutgoing(EntityId source) {
    auto it = outgoingRelations_.find(source.index());
    if (it == outgoingRelations_.end()) {
        return;
    }
    bool touchedHierarchy = false;
    for (RelationId rel : it->second) {
        if (rel == kRelationChildOf) {
            touchedHierarchy = true;
        }
        const Key fwdKey{source.index(), rel};
        if (auto fit = forward_.find(fwdKey); fit != forward_.end()) {
            for (EntityId tgt : fit->second) {
                const Key revKey{tgt.index(), rel};
                if (auto rit = reverse_.find(revKey); rit != reverse_.end()) {
                    auto& srcs = rit->second;
                    srcs.erase(std::remove_if(srcs.begin(), srcs.end(),
                                              [source](EntityId e) { return e.index() == source.index(); }),
                               srcs.end());
                    if (srcs.empty()) {
                        reverse_.erase(rit);
                    }
                }
            }
            forward_.erase(fit);
        }
    }
    outgoingRelations_.erase(it);
    if (touchedHierarchy) {
        ++hierarchyVersion_;
    }
}

void RelationStore::clearIncoming(EntityId target) {
    auto it = incomingRelations_.find(target.index());
    if (it == incomingRelations_.end()) {
        return;
    }
    bool touchedHierarchy = false;
    for (RelationId rel : it->second) {
        if (rel == kRelationChildOf) {
            touchedHierarchy = true;
        }
        const Key revKey{target.index(), rel};
        reverse_.erase(revKey);
    }
    incomingRelations_.erase(it);
    if (touchedHierarchy) {
        ++hierarchyVersion_;
    }
}

} // namespace cyorbe
