#include "effects.hpp"

namespace wz {

using K = Effect::Kind;

const char* effectName(K k) {
    static constexpr const char* n[] = {"Wet", "Burning", "Chilled", "Frozen", "Drained", "Haste", "Ward", "Resist", "Healing", "Safe"};
    static_assert(std::size(n) == kEffects);
    return n[size_t(k)];
}
const char* effectText(K k) {
    static constexpr const char* n[] = {
        "Lightning hurts you much more, and {cold} freezes you. {fire} dries you.",
        "You lose health until it goes out. {water} or {cold} puts it out.",
        "You walk slower. {fire} warms you up, but burns a little.",
        "You can neither walk nor cast, and {earth} hurts much more. {fire} ends it early, and so do Nullify and the Sanctuary of a friend.",
        "You have just healed yourself. Until this runs out, your own healing is weaker. The beams of friends are not.",
        "You walk faster.",
        "Takes damage for you until it is used up. {shield} on yourself.",
        "Much less damage from that element, and none of its effects. {shield} with that element on yourself.",
        "Heals you bit by bit. {shield} {life} on yourself.",
        "Nothing can hurt you yet. It ends when you cast.",
    };
    static_assert(std::size(n) == kEffects);
    return n[size_t(k)];
}
Element effectElement(K k) {
    using enum Element;
    static constexpr Element e[] = {Water, Fire, Cold, Ice, Life, Lightning, Shield, Shield, Life, None};
    static_assert(std::size(e) == kEffects);
    return e[size_t(k)];
}

void Effects::update(const PlayerCore& c, const OwnTimes& t, u16 mask) {
    const u16 resist = mask & u16(~(1u << int(Element::Life))); // Life stands for the heal shield
    const float now[] = {t.wet, t.burn, c.freeze > 0 ? 0.f : c.chill, c.freeze, t.tired >= 1 ? t.tired : 0.f, c.haste, t.ward, resist ? t.resist : 0.f, t.regen, t.protect};
    static_assert(std::size(now) == kEffects);
    m_all.clear();
    for (size_t i = 0; i < std::size(now); ++i) {
        const float left = c.alive ? now[i] : 0.f;
        if (left > m_left[i] + 0.05f || m_left[i] <= 0) m_full[i] = left; // it has just begun, or has been renewed
        m_left[i] = left;
        if (left > 0) m_all.push_back({K(i), left, std::max(m_full[i], 0.01f), K(i) == K::Resist ? resist : u16(0)});
    }
}
const Effect* Effects::find(K k) const {
    for (const Effect& e : m_all)
        if (e.kind == k) return &e;
    return nullptr;
}

} // namespace wz
