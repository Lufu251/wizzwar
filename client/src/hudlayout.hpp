// Where everything in the HUD goes, for every shape of screen and every interface size. No rendering, so the tests can check that nothing overlaps.
#pragma once
#include "camera.hpp"
#include "style.hpp"
#include <algorithm>
#include <array>
#include <vector>

namespace wz {

struct Box {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float width() const { return x1 - x0; }
    float height() const { return y1 - y0; }
    glm::vec2 middle() const { return {(x0 + x1) / 2, (y0 + y1) / 2}; }
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    bool overlaps(const Box& o) const { return !empty() && !o.empty() && x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
    bool holds(glm::vec2 p, float around = 0) const { return !empty() && p.x > x0 - around && p.x < x1 + around && p.y > y0 - around && p.y < y1 + around; }
};

// The scale of a panel that is as high as what is in it. Text breaks at other places when it gets smaller, so a panel that was too
// high may look as if it fitted again. It only grows when what is in it got shorter since it had to shrink; otherwise it would jump
// between two sizes for ever.
class PanelFit {
public:
    // most: the largest scale it may have. need: how high it was in the last picture, divided by its scale then. room: how high it may be
    float next(float most, float need, float room) {
        const float want = need > 0 && need * most > room ? std::floor(room / need * 100) / 100 : most;
        if (most != m_most || room != m_room) m_scale = 0; // another window or another setting
        if (m_scale > 0 && want >= m_scale) {
            if (m_shrunk) m_tight = need, m_shrunk = false;
            if (need >= m_tight) return m_scale;
            m_scale = want, m_tight = kNever;
        } else {
            m_shrunk = m_scale > 0;
            if (!m_shrunk) m_tight = kNever;
            m_scale = want;
        }
        m_most = most, m_room = room;
        return m_scale;
    }
    void reset() { *this = {}; }

private:
    static constexpr float kNever = 1e9f;
    float m_scale = 0, m_most = 0, m_room = 0;
    float m_tight = kNever; // what it needed right after it had to shrink
    bool m_shrunk = false;  // in the last picture
};

// The lobby has one line for each wizard. Half of them belong to each team, and a larger one takes some from the other, so that what is below both never moves
constexpr std::array<int, 2> teamLines(int blue, int red, int all = kMaxPlayers) {
    return {std::max(blue, std::min(all / 2, all - red)), std::max(red, std::min(all / 2, all - blue))};
}

struct HudWants {
    int magicks = 3;       // how many cards
    bool keys = true;      // the elements with their keys, at the lower left
    int points = 0;        // places to hold
    bool wizards = false;  // a row with everyone below the score
    bool rounds = true;    // with the rounds that each has won
    bool boss = false;     // the health of the Lich, below all that
};

struct HudLayout {
    float scale = 1;       // of the whole HUD
    bool compact = false;  // large for this screen: symbols instead of names
    Box frame;             // the common picture. Everything around it is dark on wide screens
    Box score, second;     // clock and score; the points or the wizards below them
    Box boss;              // its name and its health
    Box banner;            // one line about the match
    Box feed, lesson;      // upper right; the tutorial, upper middle
    Box keys, magicks;     // lower left and lower right
    Box health, queue, hint, news; // lower middle, from the bottom to the top
    Box death;             // instead of health and queue while we are down
    Box harm[2], help[2];  // room for the effects: next to the queue, and next to the health bar
    float slot = 0;        // half a tile of the queue
    float keySize = 0;     // half a tile of the keys
    glm::vec2 card{0};     // one magick
    int cardsPerRow = 1;

    static constexpr float kChip = 46, kChipWide = 142, kChipSmall = 58; // height, width with and without a name

    HudLayout() = default;
    HudLayout(glm::vec2 screen, float wanted, const HudWants& w) {
        const glm::vec4 f = commonFrame(screen);
        frame = {f.x, f.y, f.x + f.z, f.y + f.w};
        scale = std::min(wanted, 1.6f * f.z / 1920); // more than that does not fit
        compact = scale * 1920 / f.z > 1.22f;
        auto px = [&](float v) { return v * scale; };
        const float W = screen.x, H = screen.y, cx = W / 2, m = px(look::margin);

        // Lower middle
        const float half = std::min(px(225), 0.13f * f.z);
        health = {cx - half, H - m - px(36), cx + half, H - m};
        slot = px(compact ? 27.f : 30.f);
        queue = {cx - slot * 3.2f, health.y0 - px(18) - 2 * slot, cx + slot * 3.2f, health.y0 - px(18)};
        hint = {cx - px(170), queue.y0 - px(44), cx + px(170), queue.y0 - px(8)};
        const float newsHalf = std::min(px(380), 0.3f * f.z);
        news = {cx - newsHalf, hint.y0 - px(6) - px(40) * (compact ? 2.f : 3.f), cx + newsHalf, hint.y0 - px(6)};

        // Lower corners
        keySize = px(compact ? 22.f : 25.f);
        if (w.keys) keys = {m, H - m - 4 * keySize - px(2 * 20 + 6), m + keySize * 9.9f, H - m};
        const int n = std::max(w.magicks, 0);
        card = {px(compact ? 90.f : 136.f), px(compact ? 80.f : 90.f)};
        const float between = px(8), room = W - m - health.x1 - px(20);
        cardsPerRow = std::max(1, std::min({n, 4, int((room + between) / (card.x + between))}));
        const int rows = n ? (n + cardsPerRow - 1) / cardsPerRow : 0;
        if (n) magicks = {W - m - float(cardsPerRow) * (card.x + between) + between, H - m - float(rows) * (card.y + between) + between, W - m, H - m};

        if (n) news = {cx - std::min(newsHalf, magicks.x0 - px(12) - cx), news.y0, cx + std::min(newsHalf, magicks.x0 - px(12) - cx), news.y1};

        // Effects: bad ones to the left of the middle, good ones to the right
        const float gap = px(12), h = px(kChip), left = w.keys ? keys.x1 + gap : m, right = n ? magicks.x0 - gap : W - m;
        const float y[2] = {(queue.y0 + queue.y1) / 2 - h / 2, health.y1 - h};
        const Box beside[2] = {queue, health};
        for (int i = 0; i < 2; ++i) {
            const float most = px(3 * (kChipWide + 8) - 8);
            harm[i] = {std::max(left, beside[i].x0 - gap - most), y[i], beside[i].x0 - gap, y[i] + h};
            help[i] = {beside[i].x1 + gap, y[i], std::min(right, beside[i].x1 + gap + most), y[i] + h};
        }
        const float deathHalf = std::min(px(330), right - cx);
        death = {cx - deathHalf, H - m - px(188), cx + deathHalf, H - m};

        // Top
        const bool night = w.wizards && !w.rounds; // one plate is enough there
        score = {cx - px(222), px(12), cx + px(222), px(12) + px(night ? 64.f : 98.f)};
        const bool below = w.points > 0 || w.wizards;
        const float wide = w.wizards ? px(8 * 58) / 2 : px(222);
        if (below) second = {cx - wide, score.y1 + px(4), cx + wide, score.y1 + px(4) + px(!w.wizards ? 58.f : w.rounds ? 74.f : 48.f)};
        float top = below ? second.y1 : score.y1;
        if (w.boss) boss = {cx - px(222), top + px(4), cx + px(222), top + px(48)}, top = boss.y1;
        const float side = cx - std::max(wide, px(222)) - px(16) - m;
        feed = {W - m - std::min(px(400), side), px(18), W - m, px(18) + 5 * px(39)};
        const float bannerHalf = std::min(0.32f * f.z, feed.x0 - px(12) - cx);
        banner = {cx - bannerHalf, top + px(8), cx + bannerHalf, top + px(8) + px(94)};
        const float lessonHalf = std::min(px(330), feed.x0 - px(12) - cx);
        lesson = {cx - lessonHalf, score.y0, cx + lessonHalf, frame.middle().y - px(60)}; // instead of the score
    }

    // Everything that lies over the fight all the time, or at any moment
    std::vector<Box> zones() const {
        std::vector<Box> v;
        for (const Box& b : {score, second, boss, feed, keys, magicks, health, queue, hint, harm[0], harm[1], help[0], help[1]})
            if (!b.empty()) v.push_back(b);
        return v;
    }

    // The same, and what appears now and then: no sign may lie there
    std::vector<Box> taken() const {
        std::vector<Box> v = zones();
        if (!news.empty()) v.push_back({news.x0, news.y1 - 40 * scale, news.x1, news.y1}); // the first line, which is mostly the only one
        return v;
    }

    // Places for this many chips on one side: with names if they all fit like that, otherwise as symbols. Those for which there is no room are left out
    struct Cells { std::vector<Box> at; bool names = true; };
    Cells cells(const Box (&side)[2], int count, bool toTheLeft) const {
        const float between = 8 * scale;
        for (bool names : {true, false}) {
            if (names && compact) continue;
            const float w = (names ? kChipWide : kChipSmall) * scale;
            Cells c{{}, names};
            for (const Box& row : side)
                for (int i = 0; int(c.at.size()) < count && float(i + 1) * w + float(i) * between <= row.width() + 0.5f; ++i) {
                    const float a = float(i) * (w + between);
                    if (toTheLeft) c.at.push_back({row.x1 - a - w, row.y0, row.x1 - a, row.y1});
                    else c.at.push_back({row.x0 + a, row.y0, row.x0 + a + w, row.y1});
                }
            if (int(c.at.size()) >= count || !names) return c;
        }
        return {};
    }

    // Where a sign for something out of sight goes: at the edge of the picture in that direction, but not on top of the HUD
    glm::vec2 atEdge(glm::vec2 direction, float radius) const {
        const glm::vec2 c = frame.middle();
        const float len = glm::length(direction);
        const glm::vec2 dir = len > 0.001f ? direction / len : glm::vec2(0, -1);
        const glm::vec2 half{frame.width() / 2 - radius * 1.3f, frame.height() / 2 - radius * 1.3f};
        const std::vector<Box> z = taken();
        float reach = 1 / std::max(std::abs(dir.x) / half.x, std::abs(dir.y) / half.y);
        auto covered = [&](glm::vec2 p) { return std::any_of(z.begin(), z.end(), [&](const Box& b) { return b.holds(p, radius); }); };
        while (reach > frame.height() * 0.12f && covered(c + dir * reach)) reach -= std::max(2.f, radius * 0.2f);
        return c + dir * reach;
    }
};

} // namespace wz
