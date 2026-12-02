#include <doctest/doctest.h>

#include <string>

#include "core/Config.h"
#include "items/InventoryOps.h"
#include "items/ItemDef.h"
#include "items/ItemRegistry.h"
#include "ui/MenuUi.h"

using namespace zl;

namespace {

std::string MakeJson(const std::string& body) {
    return std::string("{\n  \"format\": \"items-v1\",\n  \"items\": [\n") +
           body + "\n  ]\n}\n";
}

bool Contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

TEST_CASE("M37-T3：light 物品字段解析与校验") {
    items::ItemRegistry registry;
    std::string error;
    auto load = [&](const std::string& body) {
        error.clear();
        return registry.LoadFromString(MakeJson("    " + body), "test", &error);
    };

    REQUIRE(load(R"({ "id": "flashlight", "name": "手电筒", "icon": "i", "weight": 0.5, "maxStack": 1, "type": "light", "light": { "kind": "flashlight", "radius": 6.5, "chargeSeconds": 480 } })"));
    const items::ItemDef* flashlight = registry.Find("flashlight");
    REQUIRE(flashlight != nullptr);
    CHECK(flashlight->type == items::ItemType::Light);
    REQUIRE(flashlight->light.has_value());
    CHECK(flashlight->light->kind == items::HandheldLightKind::Flashlight);
    CHECK(flashlight->light->radius == doctest::Approx(6.5f));
    CHECK(flashlight->light->chargeSeconds == doctest::Approx(480.0f));

    REQUIRE(load(R"({ "id": "lantern", "name": "提灯", "icon": "i", "weight": 1.2, "maxStack": 1, "type": "light", "light": { "kind": "lantern" } })"));
    const items::ItemDef* lantern = registry.Find("lantern");
    REQUIRE(lantern != nullptr);
    REQUIRE(lantern->light.has_value());
    CHECK(lantern->light->kind == items::HandheldLightKind::Lantern);
    CHECK(lantern->light->radius == doctest::Approx(5.0f));
    CHECK(lantern->light->chargeSeconds == doctest::Approx(480.0f));

    CHECK_FALSE(load(R"({ "id": "bad_kind", "name": "x", "icon": "i", "weight": 1, "maxStack": 1, "type": "light", "light": { "kind": "torch" } })"));
    CHECK(Contains(error, "light.kind"));
    CHECK_FALSE(load(R"({ "id": "bad_radius", "name": "x", "icon": "i", "weight": 1, "maxStack": 1, "type": "light", "light": { "kind": "flashlight", "radius": 0.5 } })"));
    CHECK(Contains(error, "light.radius"));
    CHECK_FALSE(load(R"({ "id": "bad_charge", "name": "x", "icon": "i", "weight": 1, "maxStack": 1, "type": "light", "light": { "kind": "flashlight", "chargeSeconds": 5 } })"));
    CHECK(Contains(error, "light.chargeSeconds"));
    CHECK_FALSE(load(R"({ "id": "missing_light", "name": "x", "icon": "i", "weight": 1, "maxStack": 1, "type": "light" })"));
    CHECK(Contains(error, "必须提供 'light'"));
    CHECK_FALSE(load(R"({ "id": "wrong_type", "name": "x", "icon": "i", "weight": 1, "maxStack": 1, "type": "generic", "light": { "kind": "flashlight" } })"));
    CHECK(Contains(error, "仅适用于 light 类型"));
    CHECK_FALSE(load(R"({ "id": "light_with_use", "name": "x", "icon": "i", "weight": 1, "maxStack": 1, "type": "light", "light": { "kind": "flashlight" }, "use": { "heal": 1 } })"));
    CHECK(Contains(error, "不能同时声明"));
}

TEST_CASE("M37-T3：开关、电量消耗与耗尽自动关闭") {
    items::ItemDef def;
    def.id = "flashlight";
    def.type = items::ItemType::Light;
    def.light = items::HandheldLightDef{items::HandheldLightKind::Flashlight, 6.0f,
                                        480.0f};
    ecs::ItemInstance item{"flashlight", 1, 1.0f, 0};

    CHECK_FALSE(items::IsHandheldLightActive(def, item));
    CHECK(items::HandheldLightRemainingSeconds(def, item) == doctest::Approx(0.0f));
    CHECK(items::ToggleHandheldLight(item, def));
    CHECK(item.loadedAmmo == 1);
    CHECK(items::IsHandheldLightActive(def, item));
    CHECK(items::HandheldLightRemainingSeconds(def, item) ==
          doctest::Approx(480.0f));

    const float drained = items::DrainHandheldLight(item, def, 120.0f);
    CHECK(drained == doctest::Approx(0.25f));
    CHECK(item.condition == doctest::Approx(0.75f));
    CHECK(items::HandheldLightRemainingSeconds(def, item) ==
          doctest::Approx(360.0f));

    CHECK(items::ToggleHandheldLight(item, def));
    CHECK(item.loadedAmmo == 0);
    CHECK_FALSE(items::IsHandheldLightActive(def, item));
    CHECK(items::DrainHandheldLight(item, def, 10.0f) == doctest::Approx(0.0f));
    CHECK(item.condition == doctest::Approx(0.75f));

    CHECK(items::ToggleHandheldLight(item, def));
    (void)items::DrainHandheldLight(item, def, 100000.0f);
    CHECK(item.condition == doctest::Approx(0.0f));
    CHECK(item.loadedAmmo == 0);
    CHECK_FALSE(items::IsHandheldLightActive(def, item));
    CHECK_FALSE(items::ToggleHandheldLight(item, def));
}

TEST_CASE("M37-T3：HandheldLight 默认输入与设置页改键入口") {
    core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<std::string>("input.bindings.HandheldLight", "") == "U");

    bool menuBindingFound = false;
    for (const ui::MenuKeyBindingDef& def : ui::kMenuBindingDefs) {
        if (std::string(def.action) == "HandheldLight") {
            menuBindingFound = true;
            CHECK(std::string(def.defaultKey) == "U");
            CHECK(std::string(def.elementId) == "bind-HandheldLight");
        }
    }
    CHECK(menuBindingFound);
}

TEST_CASE("M37-T3：光源主手槽位与耗尽不可开启") {
    CHECK(items::SlotAccepts(ecs::EquipSlot::PrimaryHand, items::ItemType::Light));
    CHECK_FALSE(items::SlotAccepts(ecs::EquipSlot::Body, items::ItemType::Light));
    CHECK(std::string(items::ItemTypeToString(items::ItemType::Light)) == "light");

    items::ItemDef def;
    def.light = items::HandheldLightDef{items::HandheldLightKind::Lantern, 4.0f,
                                        600.0f};
    ecs::ItemInstance empty{"lantern", 1, 0.0f, 0};
    CHECK_FALSE(items::IsHandheldLightActive(def, empty));
    CHECK_FALSE(items::ToggleHandheldLight(empty, def));
    CHECK(empty.loadedAmmo == 0);

    ecs::ItemInstance noLightItem{"rock", 1, 1.0f, 0};
    items::ItemDef rock;
    CHECK_FALSE(items::ToggleHandheldLight(noLightItem, rock));
}
