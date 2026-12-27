// The move of the internal storage (src/sys/move.h) on folders of this computer: whole, cut off at each step, with no
// card, and with a copy that goes wrong. Built and run by tests/move.sh.
#include "../src/sys/move.h"
#include <cassert>
#include <cstdlib>
#include <map>
static std::string T;
static int sh(const std::string &c) { return system(c.c_str()); }
static bool same(const std::string &a, const std::string &b) { return !sh("diff -r '" + a + "' '" + b + "' >/dev/null 2>&1"); }
struct Stop {};
struct World {
  bool card = true, old = true, made = false, pend = false; int stopAt = 0, step = 0; std::string breakCopy;
  void tick() { if (++step == stopAt) throw Stop(); }   // the power goes
  move::Host host() {
    move::Host h; h.room = 16u << 20;
    h.oldThere = [&] { return old; };
    h.openOld = [&] { if (!old || made) { printf("move test: the old storage was read after the new one was made\n"); exit(1); } tick(); return T + "/old"; };
    h.closeOld = [&] { tick(); };
    h.makeNew = [&] { made = true; sh("rm -rf '" + T + "/new'; mkdir '" + T + "/new'"); tick(); return T + "/new"; };
    h.forgetOld = [&] { tick(); old = false; tick(); };
    h.pending = [&] { return pend; }; h.setPending = [&](bool on) { tick(); pend = on; tick(); };
    h.card = [&] { return card ? T + "/card" : std::string(); };
    h.say = [&](const char *) { tick(); };
    return h;
  }
};
static void fresh() {
  sh("rm -rf '" + T + "'/*; mkdir -p '" + T + "/old/books/A: b?' '" + T + "/old/empty' '" + T + "/card' '" + T + "/new'");
  sh("printf 'k v\\n' > '" + T + "/old/perch.cfg'; : > '" + T + "/old/zero'; head -c 100003 /dev/urandom > '" + T + "/old/books/A: b?/x.txt'; head -c 16384 /dev/urandom > '" + T + "/old/books/y.txt'");
}
#define CHECK(x) do { if (!(x)) { printf("move test: line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(int, char **v) {
  T = v[1]; std::string why;
  fresh(); { World w; auto h = w.host(); CHECK(move::run(h, why) == move::MOVED); CHECK(same(T + "/old", T + "/new")); CHECK(!move::there(T + "/card" + move::PACK)); CHECK(move::run(h, why) == move::NOTHING); }
  // the power cut at every step, then started again: always ends whole, with nothing left on the card
  int steps = 0;
  for (int at = 1; at < 40; at++) {
    fresh(); World w; w.stopAt = at; auto h = w.host(); bool cut = false;
    try { move::run(h, why); } catch (Stop &) { cut = true; }
    if (!cut) { steps = at - 1; break; }
    w.stopAt = 0; move::Result r = move::run(h, why);
    CHECK(r == move::MOVED || r == move::NOTHING); CHECK(same(T + "/old", T + "/new"));
    CHECK(sh("[ -z \"$(ls -A '" + T + "/card')\" ]") == 0);
  }
  CHECK(steps >= 7);
  fresh(); { World w; w.card = false; auto h = w.host(); CHECK(move::run(h, why) == move::NO_CARD); CHECK(w.step == 0); w.card = true; CHECK(move::run(h, why) == move::MOVED); CHECK(same(T + "/old", T + "/new")); }
  fresh(); { World w; auto h = w.host(); h.room = 50000; CHECK(move::run(h, why) == move::FAILED); CHECK(w.old && !move::there(T + "/card" + move::PACK)); }   // does not fit: left as it was
  // a pack that was damaged on the card does not count as moved, and is kept
  fresh(); { World w; auto h = w.host(); w.stopAt = 6; try { move::run(h, why); } catch (Stop &) {} w.stopAt = 0; CHECK(w.pend && move::there(T + "/card" + move::PACK));
    sh("cp '" + T + "/card" + move::PACK + "' '" + T + "/keep'; truncate -s 50000 '" + T + "/card" + move::PACK + "'"); CHECK(move::run(h, why) == move::FAILED); CHECK(!w.made && move::there(T + "/card" + move::PACK)); }
  // the card pulled out once the new storage is made: nothing is read from the old one, and the move goes on when it is back
  fresh(); { World w; auto h = w.host(); w.stopAt = 9; try { move::run(h, why); } catch (Stop &) {} w.stopAt = 0; CHECK(w.made && w.pend); w.card = false; CHECK(move::run(h, why) == move::NO_CARD); w.card = true; CHECK(move::run(h, why) == move::MOVED); CHECK(same(T + "/old", T + "/new")); }
  fresh(); { World w; w.old = false; auto h = w.host(); CHECK(move::run(h, why) == move::NOTHING); CHECK(w.step == 0); }   // a new device
  // a copy left on a card, or another device's, is never restored from; it is deleted, as it holds the settings
  fresh(); { World w; w.old = false; auto h = w.host(); sh("echo mine > '" + T + "/new/f'; cp '" + T + "/old/perch.cfg' '" + T + "/card" + move::PACK + "'"); CHECK(move::run(h, why) == move::NOTHING); CHECK(!w.made && move::there(T + "/new/f") && !move::there(T + "/card" + move::PACK)); }
  printf("move: ok (%d places to be cut off)\n", steps); return 0;
}
