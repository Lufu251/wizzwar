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

TEST(elements_cancel_and_merge_in_the_queue) {
    struct { ElementSet keys, result; } cases[] = {
        {queue({Water, Lightning}), {}}, {queue({Lightning, Earth}), {}}, {queue({Life, Arcane}), {}}, {queue({Cold, Fire}), {}}, {queue({Shield, Shield}), {}}, {queue({Fire, Fire, Cold}), spell({Fire})}, // opposites
        {queue({Water, Fire}), spell({Steam})}, {queue({Fire, Water}), spell({Steam})}, {queue({Cold, Water}), spell({Ice})}, {queue({Water, Cold, Water, Cold, Water, Cold}), spell({Ice, Ice, Ice})}};
    for (auto& c : cases) CHECK(c.keys == c.result);
    ElementSet q = queue({Fire, Earth, Earth}); // full, but these still work
    CHECK(!pushElement(q, Arcane) && q.n == 3);
    CHECK(pushElement(q, Water) && q == spell({Steam, Earth, Earth})); // merges with Fire
    CHECK(pushElement(q, Lightning) && q == spell({Steam, Earth}));    // cancels one Earth
    q = {};
    for (Element e : {Steam, Ice, Element::None}) CHECK(!pushElement(q, e)); // only made of others
}
TEST(the_strongest_element_decides_the_form) {
    std::pair<ElementSet, Form> forms[] = {
        {spell({Fire, Arcane, Shield}), Form::Barrier}, {spell({Fire, Arcane, Earth}), Form::Projectile}, {spell({Ice, Life}), Form::Projectile}, {spell({Lightning, Arcane}), Form::Beam}, {spell({Life, Fire}), Form::Beam},
        {spell({Lightning, Fire}), Form::Lightning}, {spell({Water}), Form::Spray}, {spell({Fire}), Form::Spray}, {spell({Cold}), Form::Spray}, {spell({Steam}), Form::Spray}, {{}, Form::None}};
    for (auto& [s, form] : forms) CHECK(forwardForm(s) == form);
    std::pair<ElementSet, StructureKind> shields[] = {
        {spell({Shield}), StructureKind::Barrier}, {spell({Shield, Earth, Fire}), StructureKind::SolidWall}, {spell({Ice, Shield}), StructureKind::SolidWall}, {spell({Shield, Arcane}), StructureKind::Mine}, {spell({Shield, Fire}), StructureKind::StormWall}};
    for (auto& [s, kind] : shields) CHECK(shieldStructure(s) == kind);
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
