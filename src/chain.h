// Added parts: a chain of one to eight joints on any bone of the body, for what a character's maker wants to move: a skirt, a second tail,
// a scarf, a necklace. It works like a new character's tail (tail.h, trailBehind): left where it was in the world, drawn back to its
// shape a share of the way at every beat. The numbers come from the character's own file and can be changed in the menu.
#pragma once
#include "tail.h"
#include <algorithm>
namespace chain {
using namespace tail;
constexpr int kJoints = 8, kChains = 48, kGroups = 16, kBodies = 16;
enum { kOn, kPullBack, kSpring, kFollow, kGravity, kMost, kValues };   // a group's settings, whole numbers as in the menu

struct Table { int group = 0, anchor = 0, n = 0, tag[kJoints]{}; V place[kJoints]{}, tip{}; };   // as the file has it: against the anchor, along the model's axes
struct Around { int anchor = 0; V a{}, b{}; float radius = 0; };                                  // a part of the body the chains stay out of
struct Group { char name[40]{}; int value[kValues] = {1, 35, 35, 20, 0, 45}; };

struct Shape {                       // against the anchor, at rest
    int n = 0;
    Place joint[kJoints]{};
    V tip{};
    float keepOff[kJoints][kBodies]{};   // how far the end of each piece stays from each part of the body: never more than it is at rest
    V end(int i) const { return i < n ? joint[i].t : tip; }
};
struct Input {
    Place anchor;                    // now, object axes
    float dt = 0, turn = 0, share = 1;   // SHARE: of the body's own way that counts, little in a closed vehicle
    V speed{};                       // object axes, metres a second
    int value[kValues]{};
    int bodies = 0;
    struct { V a, b; } body[kBodies]{};
};

struct Chain {
    V at[kJoints + 1]{}, was[kJoints + 1]{}, shown[kJoints + 1]{};
    bool live = false;
    float wait = 0, owed = 0, bent = 0;   // BENT: the most a joint stood off its shape, radians

    bool step(const Shape& s, const Input& in, Place* out) {
        const Q turn = in.anchor.q;
        const V root = in.anchor.t + rot(turn, s.joint[0].t);
        if (!ok(root)) return live = false;
        auto rest = [&](int i) { return in.anchor.t + rot(turn, s.end(i)); };
        if (!in.value[kOn]) {
            live = false;
            for (int i = 0; i < s.n; ++i) out[i] = {norm(mul(turn, s.joint[i].q)), rest(i)};
            return true;
        }
        if (live && (in.dt > 0.3f || len(root - at[0]) > 0.6f)) live = false;
        if (!live) {
            for (int i = 0; i <= s.n; ++i) at[i] = was[i] = shown[i] = rest(i);
            live = true, wait = owed = 0;
        }
        owed += in.turn, wait += std::fmin(in.dt, 1.f / 12);
        const int beats = int(wait / kBeat);
        wait -= float(beats) * kBeat;
        const float pull = float(in.value[kPullBack]) / 100, keep = std::fmin(0.95f, float(in.value[kSpring]) / 100), left = (1 - float(in.value[kFollow]) / 100) * in.share;
        const float hang = float(in.value[kGravity]) / 100, most = float(in.value[kMost]) / 57.29578f / 2, quick = len(in.speed);
        const V back = in.speed * (-kBeat * left * (quick > 9 ? 9 / quick : 1.f));
        for (int n = 0; n < beats; ++n) {
            const float a = owed / float(beats - n), by = -std::fmax(-0.5f, std::fmin(0.5f, a)) * left, ca = std::cos(by), sa = std::sin(by);
            owed -= a;
            auto stay = [&](V o) { return V{ca * o.x - sa * o.y, sa * o.x + ca * o.y, o.z} + back; };   // where it is when it doesn't go along
            for (int i = 0; i <= s.n; ++i) shown[i] = at[i];
            at[0] = at[0] + (root - at[0]) * (1 / float(beats - n));
            Q frame = turn;
            for (int i = 1; i <= s.n; ++i) {
                const V r = s.end(i) - s.end(i - 1), here = stay(at[i]), before = stay(was[i]);
                const float long_ = len(r);
                V aim = rot(frame, r);
                if (hang != 0) {     // its weight: the shape itself leans down, or up
                    aim = aim * (1 - std::fabs(hang)) + V{0, 0, hang > 0 ? -long_ : long_} * std::fabs(hang);
                    aim = len(aim) > 1e-5f ? aim * (long_ / len(aim)) : rot(frame, r);
                }
                V q = here + (here - before) * keep;
                q = q + (at[i - 1] + aim - q) * pull;
                V d = q - at[i - 1];
                if (len(d) < 1e-5f) d = aim;
                const Q full = arc(aim, d);
                if (const float half = std::acos(std::fmin(1.f, std::fabs(full.w))); half > most) {
                    const float k = std::sin(most) / std::sin(half);
                    d = rot(Q{full.x * k, full.y * k, full.z * k, std::cos(most)}, aim);
                }
                d = d * (long_ / std::fmax(len(d), 1e-5f));
                for (int b = 0; b < in.bodies; ++b) {
                    const float off = s.keepOff[i - 1][b];
                    if (off <= 0) continue;
                    const V e = at[i - 1] + d, line = in.body[b].b - in.body[b].a;
                    const float l2 = dot(line, line), t = l2 > 1e-8f ? std::fmax(0.f, std::fmin(1.f, dot(e - in.body[b].a, line) / l2)) : 0.f;
                    const V gap = e - (in.body[b].a + line * t);
                    const float far_ = len(gap);
                    if (far_ >= off || far_ < 1e-5f) continue;
                    d = e + gap * ((off - far_) / far_) - at[i - 1];
                    d = d * (long_ / std::fmax(len(d), 1e-5f));
                }
                was[i] = here, at[i] = at[i - 1] + d;
                frame = norm(mul(arc(rot(frame, r), d), frame));
                bent = std::fmax(bent, 2 * std::acos(std::fmin(1.f, std::fabs(arc(aim, d).w))));
            }
        }
        for (int i = 0; i <= s.n; ++i) if (!ok(at[i])) return live = false;
        const float part = wait / kBeat;     // between two beats
        V p = root;
        Q frame = turn;
        for (int i = 0; i < s.n; ++i) {
            const V one = shown[i + 1] - shown[i], two = at[i + 1] - at[i], r = s.end(i + 1) - s.end(i);
            V d = one + (two - one) * part;
            d = d * (len(r) / std::fmax(len(d), 1e-5f));
            frame = norm(mul(arc(rot(frame, r), d), frame));
            out[i] = {norm(mul(frame, s.joint[i].q)), p};
            p = p + d;
        }
        return true;
    }
};
}  // namespace chain
