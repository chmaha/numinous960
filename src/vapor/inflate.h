#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vapor
{
class Inflate
{
public:
    static bool zlib (const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t expected)
    {
        if (size < 6 || (data[0] & 15) != 8 || ((data[0] << 8) + data[1]) % 31 != 0 || (data[1] & 32) != 0) return false;
        Inflate z { data + 2, data + size - 4 };
        out.clear();
        out.reserve (expected);
        if (! z.run (out, expected) || out.size() != expected) return false;
        uint32_t a = 1, b = 0;
        for (auto v : out) { a = (a + v) % 65521; b = (b + a) % 65521; }
        const uint8_t* t = data + size - 4;
        return ((b << 16) | a) == (((uint32_t) t[0] << 24) | ((uint32_t) t[1] << 16) | ((uint32_t) t[2] << 8) | t[3]);
    }

private:
    struct Codes { uint16_t count[16] {}; uint16_t symbol[288] {}; };
    const uint8_t* p;
    const uint8_t* end;
    uint32_t hold = 0;
    int held = 0;
    bool ok = true;

    Inflate (const uint8_t* from, const uint8_t* to) : p (from), end (to) {}

    int bits (int n)
    {
        while (held < n)
        {
            if (p == end) { ok = false; return 0; }
            hold |= (uint32_t) *p++ << held;
            held += 8;
        }
        const int v = (int) (hold & ((1u << n) - 1u));
        hold >>= n;
        held -= n;
        return v;
    }

    static void build (Codes& c, const uint8_t* lengths, int n)
    {
        c = Codes {};
        for (int i = 0; i < n; ++i) ++c.count[lengths[i]];
        c.count[0] = 0;
        uint16_t at[16] {};
        for (int i = 1; i < 15; ++i) at[i + 1] = (uint16_t) (at[i] + c.count[i]);
        for (int i = 0; i < n; ++i) if (lengths[i] != 0) c.symbol[at[lengths[i]]++] = (uint16_t) i;
    }

    int decode (const Codes& c)
    {
        int code = 0, first = 0, index = 0;
        for (int length = 1; length < 16 && ok; ++length)
        {
            code |= bits (1);
            const int count = c.count[length];
            if (code - count < first) return c.symbol[index + code - first];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        ok = false;
        return 0;
    }

    bool run (std::vector<uint8_t>& out, size_t limit)
    {
        static constexpr uint16_t base[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        static constexpr uint8_t extra[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        static constexpr uint16_t farBase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        static constexpr uint8_t order[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
        for (bool last = false; ! last && ok;)
        {
            last = bits (1) != 0;
            const int type = bits (2);
            if (type == 0)
            {
                hold = 0; held = 0;
                if (end - p < 4) return false;
                const size_t n = (size_t) p[0] | ((size_t) p[1] << 8);
                p += 4;
                if ((size_t) (end - p) < n || out.size() + n > limit) return false;
                out.insert (out.end(), p, p + n);
                p += n;
                continue;
            }
            if (type == 3) return false;
            uint8_t lengths[320] {};
            Codes literal, distance;
            if (type == 1)
            {
                for (int i = 0; i < 288; ++i) lengths[i] = (uint8_t) (i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
                build (literal, lengths, 288);
                for (int i = 0; i < 30; ++i) lengths[i] = 5;
                build (distance, lengths, 30);
            }
            else
            {
                const int nl = bits (5) + 257, nd = bits (5) + 1, nc = bits (4) + 4;
                if (nl > 286 || nd > 30) return false;
                for (int i = 0; i < nc; ++i) lengths[order[i]] = (uint8_t) bits (3);
                build (literal, lengths, 19);
                uint8_t all[320] {};
                for (int i = 0; i < nl + nd && ok;)
                {
                    const int s = decode (literal);
                    if (s < 16) { all[i++] = (uint8_t) s; continue; }
                    if (s == 16 && i == 0) return false;
                    const uint8_t v = s == 16 ? all[i - 1] : (uint8_t) 0;
                    int n = s == 16 ? 3 + bits (2) : s == 17 ? 3 + bits (3) : 11 + bits (7);
                    if (i + n > nl + nd) return false;
                    while (n-- > 0) all[i++] = v;
                }
                build (literal, all, nl);
                build (distance, all + nl, nd);
            }
            while (ok)
            {
                const int s = decode (literal);
                if (s == 256) break;
                if (s < 256) { if (out.size() >= limit) return false; out.push_back ((uint8_t) s); continue; }
                if (s > 285) return false;
                int n = base[s - 257] + bits (extra[s - 257]);
                const int d = decode (distance);
                if (d > 29) return false;
                const size_t back = (size_t) farBase[d] + (size_t) bits (d < 4 ? 0 : d / 2 - 1);
                if (back > out.size() || out.size() + (size_t) n > limit) return false;
                while (n-- > 0) out.push_back (out[out.size() - back]);
            }
        }
        return ok;
    }
};
}
