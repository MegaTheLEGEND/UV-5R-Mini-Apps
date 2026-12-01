// BITCHAT: unpacking (deflate), in the Work's own room: never while cryptography runs.
#include "bitchat.hpp"

namespace {

class Inflate {
public:
	Inflate(const uint8_t *from, unsigned n) : p(from), size(n) {}
	int run();                              // the length in W->plain, -1: it can't be

private:
	unsigned bits(unsigned n);
	void codes(int t, const uint8_t *len, unsigned n);
	unsigned code(int t);
	void give(uint8_t b);
	void block();

	const uint8_t *p;
	unsigned size, pos = 0, bit = 0;
	uint8_t *out = W->plain;
	unsigned made = 0;
	static constexpr unsigned max = sizeof W->plain;
	bool bad = false;
};

unsigned Inflate::bits(unsigned n)
{
	unsigned v = 0;

	for (unsigned i = 0; i < n; i++) {
		if (pos >= size) {
			bad = true;
			return 0;
		}
		v |= (unsigned)(p[pos] >> bit & 1) << i;
		if (++bit == 8) {
			bit = 0;
			pos++;
		}
	}
	return v;
}

void Inflate::codes(int t, const uint8_t *len, unsigned n)
{
	uint16_t *c = W->count[t];

	for (int i = 0; i < 16; i++)
		c[i] = 0;
	for (unsigned i = 0; i < n; i++)
		c[len[i]]++;
	c[0] = 0;
	W->offs[1] = 0;
	for (int i = 1; i < 15; i++)
		W->offs[i + 1] = (uint16_t)(W->offs[i] + c[i]);
	for (unsigned i = 0; i < n; i++)
		if (len[i])
			W->symbol[t][W->offs[len[i]]++] = (uint16_t)i;
}

unsigned Inflate::code(int t)
{
	int c = 0, first = 0, at = 0;

	for (int i = 1; i < 16; i++) {
		int n = W->count[t][i];
		c |= (int)bits(1);
		if (c - n < first)
			return W->symbol[t][at + (c - first)];
		at += n;
		first = (first + n) << 1;
		c <<= 1;
		if (bad)
			return 256;
	}
	bad = true;
	return 256;
}

void Inflate::give(uint8_t b)
{
	if (made >= max)
		bad = true;
	else
		out[made++] = b;
}

void Inflate::block()
{
	static const uint16_t LB[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
	for (;;) {
		unsigned s = code(0);
		if (bad || s == 256)
			return;
		if (s < 256) {
			give((uint8_t)s);
			continue;
		}
		s -= 257;
		if (s > 28) {
			bad = true;
			return;
		}
		unsigned n = LB[s] + (s < 8 || s == 28 ? 0 : bits((s - 4) / 4)), d = code(1);
		if (d > 29) {
			bad = true;
			return;
		}
		d = d < 4 ? d + 1 : (((2u + (d & 1u)) << ((d - 2) / 2)) + 1u + bits((d - 2) / 2));
		if (d > made) {
			bad = true;
			return;
		}
		while (n-- && !bad)
			give(out[made - d]);
	}
}

int Inflate::run()
{
	static const uint8_t ORD[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	bool last;

	if (size > 2 && (p[0] & 15) == 8 && !((p[0] << 8 | p[1]) % 31))
		pos = 2;                               // with zlib's two bytes in front
	do {
		last = bits(1);
		unsigned kind = bits(2);
		uint8_t *l = W->lengths;
		if (kind == 0) {
			if (bit) {
				bit = 0;
				pos++;
			}
			unsigned k = bits(16);
			(void)bits(16);
			while (k-- && !bad)
				give((uint8_t)bits(8));
		} else if (kind == 1) {
			for (int i = 0; i < 288; i++)
				l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			codes(0, l, 288);
			for (int i = 0; i < 30; i++)
				l[i] = 5;
			codes(1, l, 30);
			block();
		} else if (kind == 2) {
			unsigned nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4, i;
			for (i = 0; i < 19; i++)
				l[ORD[i]] = i < nc ? (uint8_t)bits(3) : 0;
			codes(0, l, 19);
			for (i = 0; i < nl + nd && !bad; ) {
				unsigned s = code(0), k = 1;
				uint8_t v = (uint8_t)s;
				if (s > 15) {
					v = s == 16 && i ? l[i - 1] : 0;
					k = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
				}
				while (k-- && i < nl + nd)
					l[i++] = v;
			}
			codes(0, l, nl);
			codes(1, l + nl, nd);
			block();
		} else
			bad = true;
	} while (!last && !bad);
	return bad ? -1 : (int)made;
}

}

// what p packs into W->plain: its length, -1: it can't be
int inflate(const uint8_t *p, unsigned n) { return Inflate(p, n).run(); }

#pragma clang attribute pop
