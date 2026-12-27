#include "nav.hpp"
#include <queue>

namespace wz {

static constexpr float kBody = 0.6f; // a wizard

NavGrid::NavGrid(const Arena& arena)
    : a(arena), w(int(a.half.x * 2 / kCell) + 1), h(int(a.half.y * 2 / kCell) + 1), open(size_t(w * h)), m_edge(size_t(w * h)) {
    for (int i = 0; i < w * h; ++i) {
        const vec2 p = at(i);
        open[size_t(i)] = !a.blocked(p, kBody);
        if (!open[size_t(i)] || a.gaps.empty()) continue;
        float gap = 10;
        for (const Obstacle& o : a.obstacles)
            if (o.gap) gap = std::min(gap, o.isCircle ? glm::length(p - o.box.pos) - o.radius : distanceTo(o.box, p));
        m_edge[size_t(i)] = std::max(0.f, 1.8f - gap);
    }
}

int NavGrid::openCell(vec2 p) const {
    const int c = cell(p);
    if (open[size_t(c)]) return c;
    int best = -1;
    float nearest = 1e9f;
    for (int r = 1; r <= 6 && best < 0; ++r)
        for (int y = std::max(0, c / w - r); y <= std::min(h - 1, c / w + r); ++y)
            for (int x = std::max(0, c % w - r); x <= std::min(w - 1, c % w + r); ++x)
                if (const int i = y * w + x; open[size_t(i)])
                    if (const float d = glm::length(at(i) - p); d < nearest) nearest = d, best = i;
    return best;
}

std::vector<float> NavGrid::flood(const std::vector<int>& from, vec2 closed, float r) const {
    std::vector<float> d(open.size(), -1);
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> q;
    for (int c : from) q.push({0.f, c});
    while (!q.empty()) {
        auto [dist, c] = q.top();
        q.pop();
        if (d[size_t(c)] >= 0 || !open[size_t(c)] || glm::length(at(c) - closed) < r) continue;
        d[size_t(c)] = dist;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                int cx = c % w + x, cy = c / w + y;
                if ((x || y) && cx >= 0 && cy >= 0 && cx < w && cy < h) q.push({dist + kCell * (x && y ? 1.4142f : 1.f), cy * w + cx});
            }
    }
    return d;
}

static bool walled(vec2 p, std::span<const Obb> walls) {
    return std::any_of(walls.begin(), walls.end(), [&](const Obb& b) { return distanceTo(b, p) < kBody + 0.05f; });
}

bool NavGrid::straight(vec2 from, vec2 to, std::span<const Avoid> avoid, std::span<const Obb> walls) const {
    const vec2 d = to - from;
    const float len = glm::length(d);
    for (float t = 0.25f; t < len + 0.25f; t += 0.25f) {
        const vec2 p = from + d * std::min(1.f, t / std::max(len, 0.01f));
        if (a.blocked(p, kBody) || (!walls.empty() && walled(p, walls))) return false;
        if (len > 0.5f && m_edge[size_t(cell(p))] > 0.9f) return false; // along an edge the grid knows better
        for (const Avoid& z : avoid)
            if (glm::length(p - z.pos) < z.radius && glm::length(from - z.pos) >= z.radius) return false;
    }
    return true;
}

std::vector<vec2> NavGrid::path(vec2 from, vec2 to, std::span<const Avoid> avoid, std::span<const Obb> walls) const {
    const int start = openCell(from), goal = openCell(to);
    if (start < 0 || goal < 0) return {};
    std::vector<float> cost(open.size(), 1e9f);
    std::vector<int> came(open.size(), -1);
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> q;
    auto left = [&](int c) { // as if nothing were in the way
        const float x = float(std::abs(c % w - goal % w)), y = float(std::abs(c / w - goal / w));
        return kCell * (std::max(x, y) + 0.4142f * std::min(x, y));
    };
    cost[size_t(start)] = 0;
    q.push({left(start), start});
    while (!q.empty()) {
        const auto [f, c] = q.top();
        q.pop();
        if (c == goal) break;
        if (f > cost[size_t(c)] + left(c) + 0.001f) continue; // a better way here was found since
        const int cx = c % w, cy = c / w;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                const int nx = cx + x, ny = cy + y, n = ny * w + nx;
                if ((!x && !y) || nx < 0 || ny < 0 || nx >= w || ny >= h || !open[size_t(n)]) continue;
                if (x && y && (!open[size_t(cy * w + nx)] || !open[size_t(ny * w + cx)])) continue; // not across a corner
                const vec2 p = at(n);
                float each = 1 + m_edge[size_t(n)];
                for (const Avoid& z : avoid)
                    if (glm::length(p - z.pos) < z.radius) each += z.cost;
                if (!walls.empty() && walled(p, walls)) each += 40; // they do not stand forever, and may be all around
                const float g = cost[size_t(c)] + kCell * (x && y ? 1.4142f : 1.f) * each;
                if (g >= cost[size_t(n)]) continue;
                cost[size_t(n)] = g;
                came[size_t(n)] = c;
                q.push({g + left(n), n});
            }
    }
    if (goal != start && came[size_t(goal)] < 0) return {};
    std::vector<vec2> cells;
    for (int c = goal; c >= 0; c = c == start ? -1 : came[size_t(c)]) cells.push_back(at(c));
    std::reverse(cells.begin(), cells.end());
    if (glm::length(to - cells.back()) < kCell && !a.blocked(to, kBody)) cells.back() = to;
    // Only the corners: from each one straight to the farthest place that can be reached like that
    std::vector<vec2> way;
    vec2 here = from;
    for (size_t i = 0; i < cells.size();) {
        size_t next = i;
        for (size_t k = i + 1; k < cells.size() && straight(here, cells[k], avoid, walls); ++k) next = k;
        way.push_back(here = cells[next]);
        i = next + 1;
    }
    return way;
}

} // namespace wz
