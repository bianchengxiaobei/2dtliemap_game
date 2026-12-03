#include "game/RenderCollectSystem.h"

#include <algorithm>
#include <cmath>

#include "characters/components/CharacterComponents.h"
#include "characters/components/CombatComponents.h"
#include "core/Constants.h"
#include "ecs/components/CommonComponents.h"
#include "game/Animals.h"
#include "game/VehicleComponents.h"
#include "game/VerticalTraversal.h"
#include "world/WorldCoords.h"

namespace zl::game {

void RenderCollectSystem::Collect(ecs::EcsWorld& world, const ecs::SpatialIndex& index,
                                  const AssetProvider& assets, const ViewRect& view,
                                  const render::FloorView& floorView,
                                  bool verticalCulling,
                                  std::vector<render::DrawItem>& items,
                                  bool deferredCharacters) {
    entt::registry& registry = world.Registry();
    const int cx0 = world::FloorDiv(view.gxMin, core::kChunkSize);
    const int cx1 = world::FloorDiv(view.gxMax, core::kChunkSize);
    const int cy0 = world::FloorDiv(view.gyMin, core::kChunkSize);
    const int cy1 = world::FloorDiv(view.gyMax, core::kChunkSize);

    index.ForEachInChunks(cx0, cy0, cx1, cy1, [&](const ecs::Entity e) {
        const auto* pos = registry.try_get<ecs::Position>(e);
        const auto* sprite = registry.try_get<ecs::SpriteRef>(e);
        if (pos == nullptr || sprite == nullptr) {
            return;
        }
        float drawX = pos->x;
        float drawY = pos->y;
        int drawZ = pos->z;
        float visualOffsetY = 0.0f;
        if (const auto* traversal =
                registry.try_get<ecs::VerticalTraversal>(e);
            traversal != nullptr && traversal->active) {
            drawX = VerticalVisualX(*traversal);
            drawY = VerticalVisualY(*traversal);
            const float visualZ = VerticalVisualZ(*traversal);
            drawZ = static_cast<int>(std::floor(visualZ));
            visualOffsetY =
                (visualZ - static_cast<float>(drawZ)) *
                static_cast<float>(core::kFloorPx);
        }
        if (!view.Contains(drawX, drawY)) {
            return;
        }
        if (verticalCulling && !floorView.Contains(drawZ)) {
            return;
        }
        const std::vector<AssetProvider::Entry>* frames = assets.FramesByHash(sprite->sprite);
        if (frames == nullptr || frames->empty()) {
            return;
        }

        const auto* anim = registry.try_get<ecs::AnimState>(e);
        const auto* facing = registry.try_get<ecs::Facing>(e);
        const AssetProvider::Entry* selected = nullptr;
        if (anim != nullptr && facing != nullptr) {
            const AssetProvider::AnimationSet* set =
                assets.AnimationsByHash(sprite->sprite);
            const AssetProvider::AnimationClip* clip =
                set != nullptr ? set->Find(anim->clip) : nullptr;
            if (clip != nullptr && !clip->frames.empty()) {
                const std::size_t index = PickClipFrameIndex(clip, anim, facing);
                selected = &clip->frames[index];
            }
        }

        if (selected == nullptr) {
            const std::size_t frameIndex =
                PickLegacyFrameIndex(anim, facing, world.IdOf(e).id, frames->size());
            selected = &(*frames)[frameIndex];
        }
        if (selected->atlas == nullptr || selected->frame == nullptr) {
            return;
        }
        render::DrawItem item;
        std::uint32_t tint = sprite->tint;
        if (const auto* burning = registry.try_get<ecs::BurningZombie>(e);
            burning != nullptr && burning->remaining > 0.0f) {
            const auto* hit = registry.try_get<ecs::HitReaction>(e);
            if (hit == nullptr || hit->flashLeft <= 0.0f) {
                tint = 0xFF409AFFu;
            }
        }
        FillEntityDrawItem(drawX, drawY, drawZ, tint, world.IdOf(e).id,
                           *selected->frame, selected->atlas->Texture(), sprite->layer,
                           &item, -1, floorView.playerZ, verticalCulling);
        item.rect.y -= visualOffsetY;
        item.z = pos->z;
        item.floorRelative = drawZ - floorView.playerZ;
        item.currentFloor = drawZ == floorView.playerZ;
        if (const auto* scale = registry.try_get<ecs::SpriteScale>(e);
            scale != nullptr && scale->scale != 1.0f) {
            const float factor = std::clamp(scale->scale, 0.25f, 4.0f);
            const float centerX = item.rect.x + item.rect.w * 0.5f;
            const float bottom = item.rect.y + item.rect.h;
            item.rect.w *= factor;
            item.rect.h *= factor;
            item.rect.x = centerX - item.rect.w * 0.5f;
            item.rect.y = bottom - item.rect.h;
        }
        if (const auto* animal = registry.try_get<ecs::Animal>(e);
            animal != nullptr) {
            const float scale = AnimalVisualScale(animal->speciesId);
            if (scale != 1.0f) {
                const float centerX = item.rect.x + item.rect.w * 0.5f;
                const float bottom = item.rect.y + item.rect.h;
                item.rect.w *= scale;
                item.rect.h *= scale;
                item.rect.x = centerX - item.rect.w * 0.5f;
                item.rect.y = bottom - item.rect.h;
            }
        }
        if (const auto* variant = registry.try_get<ecs::ZombieVariant>(e);
            variant != nullptr) {
            const float scale = std::clamp(variant->visualScale, 0.5f, 2.0f);
            if (scale != 1.0f) {
                const float centerX = item.rect.x + item.rect.w * 0.5f;
                const float bottom = item.rect.y + item.rect.h;
                item.rect.w *= scale;
                item.rect.h *= scale;
                item.rect.x = centerX - item.rect.w * 0.5f;
                item.rect.y = bottom - item.rect.h;
            }
        }
        // M39-T6：倒地/尸体按 PZ bOnFloor/prone 进入延迟通道（先于站立角色/普通对象）。
        if (deferredCharacters &&
            (registry.try_get<ecs::Dying>(e) != nullptr ||
             registry.try_get<ecs::Corpse>(e) != nullptr)) {
            item.renderPass = render::RenderPass::Deferred;
            item.deferred = true;
        }
        // M39-T12：角色/载具阴影标记（默认关闭，仅在 render.characterShadows=true 时生成）。
        item.character = registry.try_get<ecs::Facing>(e) != nullptr &&
                         registry.try_get<ecs::Corpse>(e) == nullptr;
        item.vehicle = registry.all_of<ecs::Vehicle>(e);
        items.push_back(item);
    });
}

}  // namespace zl::game
