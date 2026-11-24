// Built as a real 64-bit Windows DLL for the MSVC C++ ABI; exceptions go through Microsoft's own vcruntime140.dll.
typedef unsigned long long u64; typedef unsigned u32;
extern "C" { int _fltused; __declspec(dllimport) void __stdcall RaiseException(u32, u32, u32, const u64 *); int _except_code(); }
#define EX extern "C" __declspec(dllexport)
static int log_[64], nlog; static void L(int x) { if (nlog < 64) log_[nlog++] = x; }
EX int get(int i) { return i < nlog ? log_[i] : -9999; }
EX void clr() { nlog = 0; }
struct D { int v; D(int x) : v(x) { L(x); } ~D() { L(-v); } };
struct B { int c; virtual int id() { return 1; } }; struct E2 : B { int id() override { return 2; } };
__declspec(noinline) void thrower(int k) { D d(k); if (k == 1) throw 42; if (k == 2) { E2 e; e.c = 9; throw e; } if (k == 3) throw "str"; if (k == 4) throw 2.5; }
EX int c_int() { try { D a(7); thrower(1); } catch (int x) { L(100); return x; } return 0; }
EX int c_base() { try { thrower(2); } catch (B &b) { return b.id() * 10 + b.c; } return 0; }
EX int c_all() { try { thrower(3); } catch (int) { return 1; } catch (...) { return 2; } return 0; }
EX int c_rethrow() { int r = 0; try { try { thrower(4); } catch (double d) { r = (int)(d * 2); D z(50); throw; } } catch (double d) { r += (int)(d * 4); } return r; }
EX int c_nested() { try { thrower(1); } catch (int a) { try { D q(60); thrower(4); } catch (double b) { return a + (int)b; } } return 0; }
EX int c_replace() { try { try { thrower(1); } catch (int) { throw 3.5; } } catch (double d) { return (int)(d * 2); } return 0; }
EX int c_loop(int n) { int s = 0; for (int i = 0; i < n; i++) try { if (i % 3 == 0) thrower(1); s++; } catch (int x) { s += x; } return s; }
EX int c_cb(void (*f)(int)) { try { D a(80); f(1); } catch (int x) { return x; } return 0; }
EX void raw(int k) { thrower(k); }
__declspec(noinline) void wr(volatile int *p) { *p = 1; L(98); }
__declspec(noinline) int dv(int z) { return 5 / z; }
EX int s_av() { __try { wr((int *)0x10); } __except (1) { return 11; } return 0; }
EX int s_div(int z) { __try { return dv(z); } __except (_exception_code() == 0xc0000094 ? 1 : 0) { return 12; } }
EX int s_fin() { __try { __try { L(1); wr(0); } __finally { L(2); } } __except (1) { L(3); } return 13; }
__declspec(noinline) void sraise(u32 c) { u64 p[2] = {5, 6}; RaiseException(c, 0, 2, p); L(99); }
EX int s_raise() { __try { sraise(0xe0001234); } __except (_exception_code() == 0xe0001234) { return 14; } return 0; }
EX int s_cont() { __try { sraise(0x40001111); } __except (-1) { return 0; } return 15; }
EX int s_pass() { __try { __try { sraise(0xe0000001); } __except (0) { return 1; } } __except (1) { return 16; } return 0; }
EX int s_goto() { for (int i = 0; i < 2; i++) { __try { if (i == 1) return 17; } __finally { L(20 + i); } } return 0; }
extern "C" int __stdcall DllMain(void *, u32, void *) { return 1; }
