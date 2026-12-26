#include <bit>
#include "elements.hpp"
#include "test.hpp"
using namespace wz;
using enum Element;

static ElementSet queue(std::initializer_list<Element> keys) {
    ElementSet q;
    for (Element e : keys) pushElement(q, e);
    return q;
}

TEST(opposites_cancel) {
    CHECK(queue({Water, Lightning}).empty());
    CHECK(queue({Lightning, Earth}).empty());
    CHECK(queue({Life, Arcane}).empty());
    CHECK(queue({Cold, Fire}).empty());
    CHECK(queue({Shield, Shield}).empty());
    CHECK(queue({Fire, Fire, Cold}) == queue({Fire}));
}
TEST(water_merges_into_steam_and_ice) {
    CHECK(queue({Water, Fire}) == spell({Steam}));
    CHECK(queue({Fire, Water}) == spell({Steam}));
    CHECK(queue({Cold, Water}) == spell({Ice}));
    CHECK(queue({Water, Cold, Water, Cold, Water, Cold}) == spell({Ice, Ice, Ice}));
}
TEST(queue_holds_three_but_still_merges_and_cancels_when_full) {
    ElementSet q = queue({Fire, Earth, Earth});
    CHECK(!pushElement(q, Arcane));
    CHECK(q.n == 3);
    CHECK(pushElement(q, Water)); // merges with Fire
    CHECK(q == spell({Steam, Earth, Earth}));
    CHECK(pushElement(q, Lightning)); // cancels one Earth
    CHECK(q == spell({Steam, Earth}));
}
TEST(merged_elements_cannot_be_queued_directly) {
    ElementSet q;
    CHECK(!pushElement(q, Steam));
    CHECK(!pushElement(q, Ice));
    CHECK(!pushElement(q, Element::None));
}
TEST(forward_form_priority) {
    CHECK(forwardForm(spell({Fire, Arcane, Shield})) == Form::Barrier);
    CHECK(forwardForm(spell({Fire, Arcane, Earth})) == Form::Projectile);
    CHECK(forwardForm(spell({Ice, Life})) == Form::Projectile);
    CHECK(forwardForm(spell({Lightning, Arcane})) == Form::Beam);
    CHECK(forwardForm(spell({Life, Fire})) == Form::Beam);
    CHECK(forwardForm(spell({Lightning, Fire})) == Form::Lightning);
    for (Element e : {Water, Fire, Cold, Steam}) CHECK(forwardForm(spell({e})) == Form::Spray);
    CHECK(forwardForm({}) == Form::None);
}
TEST(shield_structures) {
    CHECK(shieldStructure(spell({Shield})) == StructureKind::Barrier);
    CHECK(shieldStructure(spell({Shield, Earth, Fire})) == StructureKind::SolidWall);
    CHECK(shieldStructure(spell({Ice, Shield})) == StructureKind::SolidWall);
    CHECK(shieldStructure(spell({Shield, Arcane})) == StructureKind::Mine);
    CHECK(shieldStructure(spell({Shield, Fire})) == StructureKind::StormWall);
}
TEST(magicks_ignore_order) {
    const GameData& gd = testData();
    CHECK(gd.findMagick(spell({Arcane, Lightning, Lightning})) == Magick::Teleport);
    CHECK(gd.findMagick(spell({Fire, Lightning, Arcane})) == Magick::Haste);
    CHECK(gd.findMagick(spell({Fire, Earth, Fire})) == Magick::MeteorStorm);
    CHECK(gd.findMagick(spell({Cold, Arcane, Cold})) == Magick::FrostNova);
    CHECK(gd.findMagick(spell({Lightning, Arcane})) == Magick::None);
    CHECK(gd.findMagick(spell({Lightning, Arcane, Arcane})) == Magick::Swap);
    CHECK(gd.findMagick(spell({Lightning, Lightning, Lightning})) == Magick::Thunderbolt);
    CHECK(gd.findMagick(spell({Shield, Life, Life})) == Magick::Sanctuary);
    // Every magick must be reachable with real key presses
    for (int i = 0; i < kMagickCount; ++i) {
        ElementSet q;
        for (int k = 0; k < gd.magickElements[i].n; ++k) pushElement(q, gd.magickElements[i].e[k]);
        CHECK(gd.findMagick(q) == Magick(i));
    }
}
TEST(magick_sets_never_hold_more_than_there_are_slots) {
    const GameData& gd = testData();
    CHECK(gd.magickSlots == 3 && gd.magickSlots < kMagickCount);
    CHECK(std::popcount(gd.allowedMagicks(kAllMagicks)) == gd.magickSlots && std::popcount(gd.allowedMagicks(0xffff)) == gd.magickSlots);
    CHECK(gd.allowedMagicks(0) == 0 && gd.allowedMagicks(MagickSet(~kAllMagicks)) == 0); // bits that mean nothing
    CHECK(gd.allowedMagicks(kDefaultMagicks) == kDefaultMagicks);
    CHECK(!hasMagick(kAllMagicks, Magick::None) && magickBit(Magick::None) == 0);
    for (int i = 0; i < kMagickCount; ++i) {
        CHECK(gd.allowedMagicks(magickBit(Magick(i))) == magickBit(Magick(i)));
        CHECK(magickFromKey(magickKey(Magick(i))) == Magick(i) && magickName(Magick(i))[0]);
    }
    CHECK(magickFromKey("") == Magick::None && magickFromKey("fireball") == Magick::None);
}
TEST(bad_balance_data_is_rejected_with_a_useful_message) {
    json j = json::parse(loadBalanceText(std::string(WZ_DATA_DIR) + "/balance"));
    auto message = [](const json& x) -> std::string {
        try { parseGameData(x.dump()); } catch (const std::exception& e) { return e.what(); }
        return "";
    };
    json a = j;
    a["forms"]["rock"].erase("chargeTime");
    CHECK(message(a).find("chargeTime") != std::string::npos);
    a = j;
    a["statuses"]["wet"]["duration"] = "long";
    CHECK(message(a).find("duration") != std::string::npos);
    a = j;
    a["magicks"]["haste"]["elements"][0] = "plasma";
    CHECK(message(a).find("plasma") != std::string::npos);
    a = j;
    a["magicks"]["swap"]["elements"] = {"arcane", "lightning", "lightning"};
    CHECK(message(a).find("teleport") != std::string::npos); // the same elements in another order
    a = j;
    a["magicks"]["slots"] = 0;
    CHECK(message(a).find("slots") != std::string::npos);
    CHECK(!message(json::array()).empty());
}
TEST(maps_load_and_are_fair) {
    for (const char* id : {"sunken_courtyard", "pumpkin_hollow"}) {
        Arena a = loadMap(id);
        CHECK(a.obstacles.size() > 10);
        // Every spawn has a matching one on the other side
        for (const Spawn& s : a.teamSpawns[0])
            CHECK(std::any_of(a.teamSpawns[1].begin(), a.teamSpawns[1].end(), [&](const Spawn& t) { return glm::length(t.pos + s.pos) < 0.01f; }));
        // and enemies cannot shoot straight at each other's spawn points
        for (const Spawn& s : a.teamSpawns[0])
            for (const Spawn& t : a.teamSpawns[1]) CHECK(glm::length(s.pos - t.pos) > 25);
        for (size_t i = 0; i < a.ffaSpawns.size(); ++i)
            for (size_t k = 0; k < i; ++k) CHECK(glm::length(a.ffaSpawns[i].pos - a.ffaSpawns[k].pos) > 8);
    }
}
