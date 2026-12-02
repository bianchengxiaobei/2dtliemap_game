#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "world/VerticalLink.h"

namespace zl::world {
class World;
}  // namespace zl::world

namespace zl::game {

// M38-T2：verticalLinks 的只读运行时索引。
// map.json 只负责数据合法性；这里在两端 chunk Loaded 后检查地板/阻挡。
// 链接不会热更新、不写存档，也不会被运行时增删。
class VerticalLinkRegistry {
public:
    struct Stats {
        int configured = 0;
        int active = 0;
        int pending = 0;
        int disabled = 0;
    };

    VerticalLinkRegistry() = default;

    void Configure(std::vector<world::VerticalLink> links, bool enabled);
    void Refresh(world::World& world);

    const std::vector<world::VerticalLink>& Links() const { return m_links; }
    const Stats& GetStats() const { return m_stats; }

    const world::VerticalLink* FindById(std::string_view id) const;
    const world::VerticalLink* FindActiveAt(int x, int y, int z) const;
    bool IsActive(std::string_view id) const;

private:
    enum class LinkState : std::uint8_t {
        Unknown = 0,
        Pending = 1,
        Active = 2,
        Disabled = 3,
    };

    struct Entry {
        world::VerticalLink link;
        LinkState state = LinkState::Unknown;
        std::string reason;
    };

    static std::string EndpointKey(int x, int y, int z);
    static bool EndpointStandable(world::World& world, const world::VerticalLinkEndpoint& endpoint,
                                  std::string* reason);

    bool m_enabled = false;
    std::vector<world::VerticalLink> m_links;
    std::vector<Entry> m_entries;
    std::unordered_map<std::string, std::size_t> m_byId;
    std::unordered_map<std::string, std::vector<std::size_t>> m_byEndpoint;
    Stats m_stats;
};

}  // namespace zl::game
