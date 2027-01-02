/* Short bodies for the lookup functions of the game's debug-built effects library (lane 1, 2026-12-25; our notes). Own code, written from what the functions do; no game code in here.
 * Compiled to x64 by tools/aot/bodies/build.py; the recompiler lifts these bytes in place of the originals (tool patch 0025, BBR_BODIES).
 * Same result to the bit, same memory written (16 bytes at *out), rax = out. Left out: the 0xCC stack fill, the stack-frame check (no arrays here), stores below the caller's stack pointer.
 * Rules: calls nothing, no stack, no constant from memory (the bytes have no relocations), the volatile registers only. */
#include <immintrin.h>
typedef unsigned u32; typedef unsigned long long u64;
typedef struct { u64 q[2]; const char* data; } Prop;            /* data = [property + 10h] */
typedef struct { float a, b, time; u32 seed; } When;            /* the third argument: the time is at +8 */
/* 1.0 from an immediate: the asm keeps the compiler from placing it in memory */
#define ONE() ({ u32 o_ = 0x3f800000; __asm__("" : "+r"(o_)); _mm_castsi128_ps(_mm_cvtsi32_si128((int)o_)); })
#define INL static inline __attribute__((always_inline))

/* index of the last key not above t (upper bound less one), 0 before the first: std::upper_bound with "t < key" as the original writes it (an unordered compare counts as "not less") */
INL u32 search(float t, const float* k, u32 n) {
  const float* p = k; long long c = (long long)n;
  while (c > 0) { long long h = c >> 1; const float* m = p + h; if (*m > t) c = h; else { p = m + 1; c -= h + 1; } }
  return p == k ? 0 : (u32)(p - k) - 1;
}
/* (1 / (k1 - k0)) * (t - k0), then max(x, 0) and min(x, 1) in the original's operand order: a NaN becomes 0 */
INL __m128 frac(float t, float k0, float k1) {
  const __m128 one = ONE(); __m128 x = _mm_mul_ss(_mm_div_ss(one, _mm_sub_ss(_mm_set_ss(k1), _mm_set_ss(k0))), _mm_sub_ss(_mm_set_ss(t), _mm_set_ss(k0)));
  return _mm_min_ss(_mm_max_ss(x, _mm_setzero_ps()), one);
}
#define NEXT(i, n) ((i) + 1u < (n) - 1u ? (i) + 1u : (n) - 1u)

__m128* fx_zero(__m128* out, const Prop* p, const When* w) { (void)p; (void)w; *out = _mm_setzero_ps(); return out; }
__m128* fx_one(__m128* out, const Prop* p, const When* w) { (void)p; (void)w; const __m128 o = ONE(); *out = _mm_shuffle_ps(o, o, 0); return out; }
__m128* fx_const1(__m128* out, const Prop* p, const When* w) { (void)w; *out = _mm_load_ss((const float*)p->data); return out; }
/* data: u32 count, two more words, count keys, count values */
__m128* fx_linear1(__m128* out, const Prop* p, const When* w) {
  const u32 n = *(const u32*)p->data; const float* k = (const float*)(p->data + 0xc); const float* v = k + n; const float t = w->time;
  const u32 i = search(t, k, n), j = NEXT(i, n); const __m128 a = _mm_load_ss(v + i), b = _mm_load_ss(v + j);
  *out = _mm_add_ss(_mm_mul_ss(_mm_sub_ss(b, a), frac(t, k[i], k[j])), a); return out;
}
/* the same with four numbers a key: the keys start at +24h */
__m128* fx_linear4(__m128* out, const Prop* p, const When* w) {
  const u32 n = *(const u32*)p->data; const float* k = (const float*)(p->data + 0x24); const float* v = k + n; const float t = w->time;
  const u32 i = search(t, k, n), j = NEXT(i, n); const __m128 a = _mm_loadu_ps(v + 4 * (u64)i), b = _mm_loadu_ps(v + 4 * (u64)j), f = frac(t, k[i], k[j]);
  *out = _mm_add_ps(_mm_mul_ps(_mm_sub_ps(b, a), _mm_shuffle_ps(f, f, 0)), a); return out;
}
u32 fx_search(float t, const float* k, u32 n) { return search(t, k, n); }

/* ---- second round (2026-12-25): modifiers, the tension curve, looping curves, four constants, the particle steps, we search ----
 * These may call the game's own functions (game_*: build.py finds them by the original's own calls) and may use the stack. */
extern float game_sqrtf(float); extern float game_fmodf(float, float); extern float game_eval(const Prop*, const When*);
#define BITS(v) ({ u32 o_ = (v); __asm__("" : "+r"(o_)); _mm_castsi128_ps(_mm_cvtsi32_si128((int)o_)); })
#define SPLAT(x) ({ const __m128 s_ = (x); _mm_shuffle_ps(s_, s_, 0); })
#define SS(f) _mm_set_ss(f)
__m128* fx_const4(__m128* out, const Prop* p, const When* w) { (void)w; *out = _mm_loadu_ps((const float*)p->data); return out; }
/* the random offset: low and high half of the seed times those of the property's first number, 23 bits of it as a number from 1 to 2, times 2 less 3, times the property's second number; the other three places give -0 */
INL __m128 offset(const Prop* p, const When* w) {
  const __m128i r = _mm_madd_epi16(_mm_cvtsi32_si128(*(const int*)p->data), _mm_cvtsi32_si128((int)w->seed));
  __m128 v = SPLAT(ONE()); v = _mm_or_ps(v, _mm_and_ps(_mm_castsi128_ps(r), BITS(0x7fffff))); v = _mm_sub_ps(_mm_add_ps(v, v), SPLAT(BITS(0x40400000)));
  return _mm_mul_ps(v, _mm_load_ss((const float*)(p->data + 4)));
}
__m128* fx_modadd(__m128* out, const __m128* in, const Prop* p, const When* w) { *out = _mm_add_ps(offset(p, w), *in); return out; }
__m128* fx_modmul(__m128* out, const __m128* in, const Prop* p, const When* w) { const __m128 i = *in; *out = _mm_add_ps(_mm_mul_ps(offset(p, w), i), i); return out; }

/* a sum and a product whose first operand stays first (the compiler may swap them): with two numbers that are not a number the first one is the answer */
#define ADD1(a, b) ({ __m128 q_ = (a); const __m128 r_ = (b); __asm__("addss %1, %0" : "+x"(q_) : "x"(r_)); q_; })
#define MUL1(a, b) ({ __m128 q_ = (a); const __m128 r_ = (b); __asm__("mulss %1, %0" : "+x"(q_) : "x"(r_)); q_; })
#define ADDP1(a, b) ({ __m128 q_ = (a); const __m128 r_ = (b); __asm__("addps %1, %0" : "+x"(q_) : "x"(r_)); q_; })
#define MULP1(a, b) ({ __m128 q_ = (a); const __m128 r_ = (b); __asm__("mulps %1, %0" : "+x"(q_) : "x"(r_)); q_; })
/* curve with tension: keys, values, tension after and before each key */
#define SUB(a, b) _mm_sub_ss(a, b)
#define MUL(a, b) _mm_mul_ss(a, b)   /* in here only one input can be not a number, so the order does not show */
#define ADD(a, b) _mm_add_ss(a, b)
INL __m128 hermite(__m128 m0, __m128 m1, __m128 t) {   /* from 0 to 1 with the slopes m0 and m1 */
  const __m128 two = BITS(0x40000000), three = BITS(0x40400000), one = ONE(), t2 = MUL(t, t), t3 = MUL(t2, t);
  const __m128 a = ADD(SUB(MUL(two, t3), MUL(three, t2)), one), b = ADD(MUL(BITS(0xc0000000), t3), MUL(three, t2)), c = ADD(SUB(t3, MUL(two, t2)), t), d = SUB(t3, t2);
  return ADD(ADD(ADD(MUL(a, _mm_setzero_ps()), MUL(b, one)), MUL(c, m0)), MUL(d, m1));
}
/* the round shape: the root of 1 - (u - 1)^2; an input the game's sqrtf answers with an error (below zero, not a number) goes to that function */
INL __m128 round_(__m128 f, u32 m0, u32 m1, int turn) {
  const __m128 one = ONE(); __m128 u = hermite(BITS(m0), BITS(m1), f); if (turn) u = SUB(one, u); const __m128 z = SUB(one, MUL(SUB(u, one), SUB(u, one)));
  u = __builtin_expect(_mm_comige_ss(z, _mm_setzero_ps()), 1) ? _mm_sqrt_ss(z) : SS(game_sqrtf(_mm_cvtss_f32(z))); return turn ? SUB(one, u) : u;
}
__m128* fx_tension1(__m128* out, const Prop* p, const When* w) {
  const u32 n = *(const u32*)p->data; const float *k = (const float*)(p->data + 0xc), *v = k + n, *A = v + n, *B = A + n; const __m128 t = _mm_load_ss(&w->time); __m128 r;
  if (_mm_comige_ss(_mm_load_ss(k), t)) r = _mm_load_ss(v);
  else if (_mm_comige_ss(t, _mm_load_ss(k + (n - 1u)))) r = _mm_load_ss(v + (n - 1u));
  else {
    u32 i = 0; while (i < n - 1u && !_mm_comige_ss(_mm_load_ss(k + (i + 1u)), t)) i++;
    const __m128 k0 = _mm_load_ss(k + i), f = _mm_div_ss(SUB(t, k0), SUB(_mm_load_ss(k + (i + 1u)), k0)), one = ONE(), P = BITS(0x3f490fdb), a = _mm_load_ss(A + i), b = _mm_load_ss(B + i);
    const int up = _mm_comigt_ss(a, P), down = up ? !_mm_comige_ss(P, b) : _mm_comigt_ss(b, P);   /* which of the two shapes each end takes; not a number: as the original's jumps */
    __m128 c = one, d = one;                                                                       /* the round shape seen from the left and from the right */
    if (up || !down) c = round_(f, 0x3fc00000, 0x3f333333, 0);
    if (!up || down) d = round_(f, 0x3f333333, 0x3fc00000, 1);
    const __m128 x = up ? ADD1(f, MUL1(_mm_div_ss(SUB(a, P), P), SUB(c, f))) : ADD1(d, MUL1(_mm_div_ss(a, P), SUB(f, d)));
    const __m128 y = down ? ADD1(f, MUL1(_mm_div_ss(SUB(b, P), P), SUB(d, f))) : ADD1(c, MUL1(_mm_div_ss(b, P), SUB(f, c)));
    const __m128 s = ADD1(x, MUL1(f, SUB(y, x))); r = ADD1(MUL1(SUB(one, s), _mm_load_ss(v + i)), MUL1(s, _mm_load_ss(v + (i + 1u))));
  }
  *out = r; return out;
}

/* a looping curve: the time's remainder by the last key, then the plain curve */
__m128* fx_loop1(__m128* out, const Prop* p, const When* w) {
  const u32 n = *(const u32*)p->data; const float* k = (const float*)(p->data + 0xc); const float* v = k + n; const float t = game_fmodf(w->time, k[n - 1u]);
  const u32 i = search(t, k, n), j = NEXT(i, n); const __m128 a = _mm_load_ss(v + i), b = _mm_load_ss(v + j);
  *out = _mm_add_ss(_mm_mul_ss(_mm_sub_ss(b, a), frac(t, k[i], k[j])), a); return out;
}

/* one step of a particle: position, direction and speed, life so far / whole life = the share of the time step */
typedef struct { u32 x0; float step, life; float pos[3], dir[3], speed; u32 seed; } Part;
INL __m128 xyz(const float* q) { return _mm_movelh_ps(_mm_unpacklo_ps(_mm_load_ss(q), _mm_load_ss(q + 1)), _mm_load_ss(q + 2)); }
INL void put(float* q, __m128 v) { _mm_storel_pi((__m64*)q, v); _mm_store_ss(q + 2, _mm_shuffle_ps(v, v, 0xaa)); }
INL __m128 length(__m128 v) { const __m128 q = _mm_mul_ps(v, v); const __m128 s = ADD1(ADD1(q, _mm_shuffle_ps(q, q, 2)), _mm_shuffle_ps(q, q, 1)); return _mm_sqrt_ps(SPLAT(s)); }
INL void move(Part* P, __m128 g, __m128 dt, __m128 pos, __m128 dir, __m128 speed, __m128* np, __m128* nd, __m128* ns) {
  __m128 v = MULP1(speed, dir); *np = ADDP1(MULP1(dt, v), pos); v = ADDP1(MULP1(dt, g), v);
  const __m128 len = length(v), inv = _mm_div_ps(SPLAT(ONE()), len); const __m128i bi = _mm_castps_si128(inv), e = _mm_castps_si128(SPLAT(BITS(0x7f800000)));
  const __m128i bad = _mm_cmpgt_epi32(_mm_and_si128(bi, _mm_castps_si128(SPLAT(BITS(0x7fffffff)))), _mm_sub_epi32(e, _mm_castps_si128(SPLAT(BITS(1)))));   /* infinite or not a number */
  v = MULP1(inv, v); *nd = _mm_or_ps(_mm_andnot_ps(_mm_castsi128_ps(bad), v), _mm_and_ps(dir, _mm_castsi128_ps(bad))); *ns = len;
}
void fx_step(void* self, Part* P, const __m128* acc, const Prop* pg, const Prop* p2, const Prop* p3, const When* w) {
  (void)self; const __m128 g = MULP1(SPLAT(SS(game_eval(pg, w))), *acc), dt = SPLAT(_mm_div_ss(_mm_load_ss(&P->step), _mm_load_ss(&P->life))); __m128 np, nd, ns;
  move(P, g, dt, xyz(P->pos), xyz(P->dir), SPLAT(_mm_load_ss(&P->speed)), &np, &nd, &ns);
  const __m128 e2 = SS(game_eval(p2, w)), e = MUL1(e2, SS(game_eval(p3, w))); const __m128 s = _mm_max_ss(_mm_add_ss(_mm_mul_ss(dt, e), ns), _mm_setzero_ps());
  put(P->pos, np); put(P->dir, nd); _mm_store_ss(&P->speed, s);
}
void fx_step2(void* self, Part* P, const __m128* acc, const Prop* pg, const Prop* p2, const Prop* p3, const When* w) {
  (void)self; const __m128 g = MULP1(SPLAT(SS(game_eval(pg, w))), *acc), dt = SPLAT(_mm_div_ss(_mm_load_ss(&P->step), _mm_load_ss(&P->life))), sp = _mm_load_ss(&P->speed); __m128 np, nd, ns, b = sp;
  const __m128 e2 = SS(game_eval(p2, w)), now = MUL1(e2, SS(game_eval(p3, w))); When o = *w; o.time = _mm_cvtss_f32(_mm_sub_ss(_mm_load_ss(&w->time), dt));
  if (o.time > 0) { const __m128 q = SS(game_eval(p2, &o)); b = MUL1(q, SS(game_eval(p3, &o))); }
  move(P, g, dt, xyz(P->pos), xyz(P->dir), SPLAT(ADD1(now, _mm_sub_ss(sp, b))), &np, &nd, &ns); put(P->pos, np); put(P->dir, nd); _mm_store_ss(&P->speed, ns);
}
/* the first owner set on the thing itself (30h, 28h) or on one of its parents (20h: parent, 28h: its owner) */
typedef struct Node { u64 a[4]; const struct Node* up; void *own, *own2; } Node;
void* fx_owner(const Node* n) { if (n->own2) return n->own2; do if (n->own) return n->own; while ((n = n->up)); return 0; }
