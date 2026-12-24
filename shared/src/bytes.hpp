// Binary archives. A message has one serialize() function that both writes and reads it, so the two can never disagree.
// The reader never reads out of bounds and rejects NaN/infinite floats; check ok() afterwards.
#pragma once
#include "types.hpp"
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace wz {

class Writer {
public:
    static constexpr bool reading = false;
    std::vector<u8> data;

    template <class T> void raw(T& v) {
        size_t n = data.size();
        data.resize(n + sizeof(T));
        std::memcpy(data.data() + n, &v, sizeof(T)); // every supported platform is little endian
    }
    void f32(float& v) { raw(v); }
    void str(std::string& s, size_t max) {
        u32 n = u32(std::min(s.size(), max));
        raw(n);
        data.insert(data.end(), s.begin(), s.begin() + n);
    }
    // Container size, at most max
    template <class V> void size(V& v, size_t max) {
        u16 n = u16(std::min(v.size(), max));
        raw(n);
        if (v.size() > max) v.resize(max);
    }
    void quant(float& v, float scale) {
        i16 q = i16(glm::clamp(std::round(v * scale), -32767.f, 32767.f));
        raw(q);
    }
    template <class E> void en(E& e, int /*count*/) { u8 b = u8(e); raw(b); }
    bool ok() const { return true; }
};

class Reader {
public:
    static constexpr bool reading = true;
    Reader(const u8* d, size_t n) : m_p(d), m_end(d + n) {}

    template <class T> void raw(T& v) {
        if (size_t(m_end - m_p) < sizeof(T)) { fail(); v = {}; return; }
        std::memcpy(&v, m_p, sizeof(T));
        m_p += sizeof(T);
    }
    void f32(float& v) {
        raw(v);
        if (!std::isfinite(v)) { v = 0; fail(); }
    }
    void str(std::string& s, size_t max) {
        u32 n = 0;
        raw(n);
        if (n > max || n > size_t(m_end - m_p)) { fail(); s.clear(); return; }
        s.assign(reinterpret_cast<const char*>(m_p), n);
        m_p += n;
    }
    template <class V> void size(V& v, size_t max) {
        u16 n = 0;
        raw(n);
        if (n > max) { fail(); n = 0; }
        v.resize(n);
    }
    void quant(float& v, float scale) {
        i16 q = 0;
        raw(q);
        v = float(q) / scale;
    }
    template <class E> void en(E& e, int count) {
        u8 b = 0;
        raw(b);
        if (b >= count) { fail(); b = 0; }
        e = E(b);
    }
    void fail() { m_ok = false; m_p = m_end; }
    bool ok() const { return m_ok; }
    bool done() const { return m_ok && m_p == m_end; }

private:
    const u8 *m_p, *m_end;
    bool m_ok = true;
};

} // namespace wz
