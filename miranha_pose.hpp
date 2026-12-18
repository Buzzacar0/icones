// miranha_pose.hpp — Motor REAL de animacoes 3D em tempo real para GTA VI 1.0.2.1!
// Baseado no mecanismo de hook do eval_pose (0x04DA5740) do VI-Emotes (skicarver522):
// escreve os quaternions locais das animacoes Mixamo (.vian v2) diretamente no crSkeleton frame
// antes do skinning do jogo — zero dependencia de .zcd ou PLAY_ENTITY_SCRIPTED_ANIM!
#pragma once

#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "main.h"
#include "pose_core.hpp"

namespace miranha_pose {

using vip::Q;
using vip::V3;
using vip::mul;
using vip::conj;
using vip::qnorm;
using vip::qdot;
using vip::slerp;

constexpr int kMaxBones = 1024;
constexpr int kClipCount = 8;

constexpr const wchar_t* kClipFiles[kClipCount] = {
    L"start_swinging.vian", // 0: Start Swinging (Mixamo)
    L"swinging.vian",       // 1: Swinging Loop (Mixamo)
    L"swing_to_land.vian",  // 2: Swing To Land (Mixamo, trimmed)
    L"low_crawl.vian",      // 3: Low Crawl / Wall Vertical (Mixamo)
    L"wall_crash.vian",     // 4: Wall Crash (Mixamo)
    L"front_flip.vian",     // 5: Mortal De Frente (360 Flip -> Air Pose)
    L"air_pose.vian",       // 6: Pose Aerea Loop (Zero T-Pose)
    L"wall_idle.vian",      // 7: Parado Na Parede (Wall Cling Idle)
};

constexpr const char* kClipNames[kClipCount] = {
    "Start Swinging (Mixamo)",
    "Swinging Loop (Mixamo)",
    "Swing To Land (Mixamo)",
    "Escalando Parede Vertical",
    "Wall Crash (Mixamo)",
    "Mortal De Frente (Flip)",
    "Pose Aerea (Miranha)",
    "Parado Na Parede (Miranha)",
};

// ---- GTA VI 1.0.2.1 verified RVAs ----
constexpr uint64_t kEvalPoseRva       = 0x04DA5740u;
constexpr uint64_t kHandleToEntityRva = 0x0526E340u;
constexpr uint64_t kPedSkeletonRva    = 0x04E258A0u;
constexpr uint64_t kBoneIndexRva      = 0x04BEA240u;
constexpr uint64_t kParentOfRva       = 0x04DA5A50u;

constexpr uint8_t kEvalPoseSig[12]       = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};
constexpr uint8_t kHandleToEntitySig[10] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB};
constexpr uint8_t kPedSkeletonSig[10]    = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0x43};
constexpr uint8_t kBoneIndexSig[10]      = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x85, 0xC9, 0x74};
constexpr uint8_t kParentOfSig[10]       = {0x4C, 0x8B, 0x41, 0x18, 0x8B, 0x81, 0xD0, 0x01, 0x00, 0x00};

// Exact 19-byte prologue of 0x144DA5740: push r15..rbx (12B) + sub rsp, 0x128 (7B)
constexpr size_t kEvalPosePatchLen = 19;

using EvalPoseFn       = uintptr_t (*)(void* state, float* frame, uint8_t* records, uintptr_t defaults);
using HandleToEntityFn = void* (*)(const uint8_t handle[16]);
using PedSkeletonFn    = void* (*)(void* ped);
using BoneIndexFn      = int (*)(void* ped, uint32_t tag);
using ParentOfFn       = int (*)(void* state, int bone);

inline double now_s() {
    static LARGE_INTEGER freq{};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) / double(freq.QuadPart);
}

inline bool is_valid_ptr(const void* p) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return a >= 0x10000u && a < 0x00007FFFFFFFFFFFull;
}

inline bool is_valid_frame_ptr(const void* p) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return a >= 0x10000u && a < 0x00007FFFFFFFFFFFull && (a & 0xFu) == 0;
}

// ---- SEH-safe leaf helpers (POD only -> compatible with MSVC /EHsc) ----

inline bool seh_check_sig(uint64_t base, uint64_t rva, const uint8_t* sig, size_t len) {
    __try {
        const auto* p = reinterpret_cast<const uint8_t*>(base + rva);
        return std::memcmp(p, sig, len) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline void* seh_handle_to_entity(HandleToEntityFn fn, const uint8_t handle[16]) {
    __try {
        return fn ? fn(handle) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

inline void* seh_ped_skeleton(PedSkeletonFn fn, void* ped) {
    __try {
        return (fn && is_valid_ptr(ped)) ? fn(ped) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

inline int seh_bone_index(BoneIndexFn fn, void* ped, uint32_t tag) {
    __try {
        return (fn && is_valid_ptr(ped)) ? fn(ped, tag) : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

inline int seh_bone_count(const uint8_t* state) {
    __try {
        if (!is_valid_ptr(state)) return -1;
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        if (groups == 0 || groups > 64) return -1;
        int n = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp)) return -1;
            n += *reinterpret_cast<const uint16_t*>(grp + 0x6C);
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

inline bool seh_bone_posed_mask(const uint8_t* state, int n, uint8_t* out_mask) {
    __try {
        if (!is_valid_ptr(state) || n <= 0) return false;
        const uint8_t* base = *reinterpret_cast<uint8_t* const*>(state);
        if (!is_valid_ptr(base)) return false;
        const uint32_t posed = *reinterpret_cast<const uint32_t*>(state + 0x1D8);
        if (posed == 0 || posed > static_cast<uint32_t>(kMaxBones)) return false;
        const auto* slots = reinterpret_cast<const int16_t*>(base + static_cast<size_t>(posed) * 0x60u + 0x30u);
        for (int b = 0; b < n; ++b)
            out_mask[b] = (slots[b] != -1) ? 1u : 0u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool seh_read_bind(const uint8_t* state, int n, float* rot4, float* pos3, int* parent, ParentOfFn parent_of) {
    __try {
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        int b = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp)) return false;
            const int cnt = *reinterpret_cast<const uint16_t*>(grp + 0x6C);
            const uint8_t* def = *reinterpret_cast<uint8_t* const*>(grp + 0x28);
            if (cnt > 0 && !is_valid_ptr(def)) return false;
            for (int i = 0; i < cnt && b < n; ++i, ++b) {
                const float* r = reinterpret_cast<const float*>(def + 0x50 * i);
                std::memcpy(rot4 + 4 * b, r, 16);
                std::memcpy(pos3 + 3 * b, r + 4, 12);
            }
        }
        for (int i = 0; i < n; ++i)
            parent[i] = parent_of(const_cast<uint8_t*>(state), i);
        return b == n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool seh_read_records(const uint8_t* records, int n, const int* bones, int count, int which, int* out) {
    __try {
        for (int i = 0; i < count; ++i) {
            const int b = bones[i];
            out[i] = (b >= 0 && b < n) ? *reinterpret_cast<const uint16_t*>(records + 12 * b + which) : 0xFFFF;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool seh_count_channel_readers(const uint8_t* records, int n, int which, const int* idx, int count, int* readers) {
    __try {
        for (int i = 0; i < count; ++i) readers[i] = 0;
        for (int b = 0; b < n; ++b) {
            const int r = *reinterpret_cast<const uint16_t*>(records + 12 * b + which) & 0x7FFF;
            for (int i = 0; i < count; ++i)
                if (idx[i] == r) ++readers[i];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool seh_read_channel(const float* frame, int idx, const float* bind, float* out, int n) {
    __try {
        if (!is_valid_frame_ptr(frame) || idx < 0 || (idx & 3) != 0 || idx >= 0x7FFC) return false;
        const float* ch = frame + idx;
        uint32_t bits[4];
        std::memcpy(bits, ch, 16);
        const bool use_default = (bits[0] & bits[1] & bits[2] & bits[3]) == 0xFFFFFFFFu;
        const float* src = use_default ? bind : ch;
        for (int k = 0; k < n; ++k) out[k] = src[k];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool seh_blend_channel(float* frame, int idx, const float* bind, const float* ours, float w) {
    __try {
        if (!is_valid_frame_ptr(frame) || idx < 0 || (idx & 3) != 0 || idx >= 0x7FFC) return false;
        float* ch = frame + idx;
        uint32_t bits[4];
        std::memcpy(bits, ch, 16);
        const bool use_default = (bits[0] & bits[1] & bits[2] & bits[3]) == 0xFFFFFFFFu;
        float orig[4];
        std::memcpy(orig, use_default ? bind : ch, 16);
        const Q bq{bind[0], bind[1], bind[2], bind[3]};
        Q target{ours[0], ours[1], ours[2], ours[3]};
        if (qdot(target, bq) < 0.0f)
            target = {-target.x, -target.y, -target.z, -target.w};
        Q q;
        if (w >= 0.999f) {
            q = target;
        } else {
            q = slerp(Q{orig[0], orig[1], orig[2], orig[3]}, target, w);
            if (qdot(q, bq) < 0.0f)
                q = {-q.x, -q.y, -q.z, -q.w};
        }
        ch[0] = q.x;
        ch[1] = q.y;
        ch[2] = q.z;
        ch[3] = q.w;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- Engine state ----

struct Engine {
    uint64_t base = 0;
    HandleToEntityFn handle_to_entity = nullptr;
    PedSkeletonFn    ped_skeleton     = nullptr;
    BoneIndexFn      bone_index       = nullptr;
    ParentOfFn       parent_of        = nullptr;

    EvalPoseFn orig_eval_pose = nullptr;
    uint8_t*   hook_target    = nullptr;
    uint8_t*   trampoline     = nullptr;
    uint8_t    orig_bytes[kEvalPosePatchLen]{};
    bool       hooked         = false;

    vip::Clip clips[kClipCount];
    bool      clip_loaded[kClipCount]{};

    std::mutex mtx;
    std::atomic<void*> active_state{nullptr};
    int       clip_idx   = -1;
    bool      loop       = false;
    float     rate       = 1.0f;
    double    t_start    = 0.0;
    double    t_stop     = 0.0;
    float     blend_in   = 0.08f;
    float     blend_out  = 0.14f;
    bool      prepared   = false;
    bool      failed     = false;
    uint32_t  frames_hit = 0;

    std::vector<int> entry_bone;
    vip::Skeleton skel;
    vip::Retarget rt;
    std::vector<Q>       out_rot;
    std::vector<V3>      out_pos;
    std::vector<uint8_t> posed_mask;
    std::vector<int>     rec_idx;
    std::vector<int>     masked;
    std::vector<int>     readers;
    std::vector<uint8_t> writable;
    std::vector<Q>       fallback_lrot;
};

inline Engine g_eng;

// ---- Braco mirando a teia (como no video): depois da animacao, gira ombro e antebraco ate apontar pro ponto ----
struct ArmAim {
    std::atomic<int>   on[2]{};          // 0 direito, 1 esquerdo
    std::atomic<float> dir[2][3]{};      // direcao para o ponto, no espaco do personagem (x direita, y frente, z cima)
    float              w[2] = {0.f, 0.f}; // peso atual (sobe/desce suave)
    double             last = 0.0;
    int                upper[2] = {-1, -1}, fore[2] = {-1, -1}, hand[2] = {-1, -1};
    bool               flip = false;      // espaco do esqueleto virado 180 graus em relacao ao personagem
    bool               ready = false;
};
inline ArmAim g_aim;

inline void setArmAim(int side, bool on, float x, float y, float z) {
    g_aim.dir[side][0].store(x); g_aim.dir[side][1].store(y); g_aim.dir[side][2].store(z);
    g_aim.on[side].store(on ? 1 : 0);
}

inline uint32_t joaat_s(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) { char c = *s; if (c >= 'A' && c <= 'Z') c = char(c + 32); h += uint8_t(c); h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}

// rotacao "do mundo" (espaco do esqueleto) de um osso, com as rotacoes locais que vamos escrever
inline Q worldRot(int b, const std::vector<int>& wmap) {
    Q acc{};
    int chain[96]; int nch = 0;
    for (int c = b; c >= 0 && nch < 96; c = g_eng.skel.parent[c]) chain[nch++] = c;
    for (int k = nch - 1; k >= 0; --k) {
        const int c = chain[k];
        const Q l = wmap[c] >= 0 ? g_eng.out_rot[wmap[c]] : g_eng.skel.bind_rot[c];
        acc = qnorm(mul(acc, l));
    }
    return acc;
}

inline void prepareArmAim(const vip::Clip& clip) {
    const char* names[2][3] = {{"SKEL_R_UpperArm", "SKEL_R_Forearm", "SKEL_R_Hand"}, {"SKEL_L_UpperArm", "SKEL_L_Forearm", "SKEL_L_Hand"}};
    for (int sd = 0; sd < 2; ++sd) {
        int* dst[3] = {&g_aim.upper[sd], &g_aim.fore[sd], &g_aim.hand[sd]};
        for (int k = 0; k < 3; ++k) {
            *dst[k] = -1;
            const uint32_t tag = joaat_s(names[sd][k]);
            for (size_t e = 0; e < clip.entries.size() && e < g_eng.skel.entry_bone.size(); ++e)
                if (clip.entries[e].tag == tag) { *dst[k] = g_eng.skel.entry_bone[e]; break; }
        }
    }
    // o lado direito do esqueleto em pose de bind deve ficar em +x; se ficar em -x, o espaco esta virado
    const int n = static_cast<int>(g_eng.skel.parent.size());
    std::vector<int> none(n, -1);
    g_aim.flip = false;
    if (g_aim.hand[0] >= 0 && g_aim.hand[1] >= 0) {
        auto bindPos = [&](int b) {
            V3 p{}; int chain[96]; int nch = 0;
            for (int c = b; c >= 0 && nch < 96; c = g_eng.skel.parent[c]) chain[nch++] = c;
            Q acc{};
            for (int k = nch - 1; k >= 0; --k) { p = p + rotate(acc, g_eng.skel.bind_pos[chain[k]]); acc = qnorm(mul(acc, g_eng.skel.bind_rot[chain[k]])); }
            return p;
        };
        const V3 r = bindPos(g_aim.hand[0]), l = bindPos(g_aim.hand[1]);
        g_aim.flip = r.x < l.x;
        char b[160]; std::snprintf(b, sizeof b, "[Icones-Pose] braco: maoD x=%.2f maoE x=%.2f -> %s", r.x, l.x, g_aim.flip ? "esqueleto virado" : "normal");
        logLine(b);
    }
    g_aim.ready = g_aim.upper[0] >= 0 && g_aim.fore[0] >= 0 && g_aim.hand[0] >= 0;
}

inline void applyArmAim() {
    if (!g_aim.ready) return;
    const double t = now_s();
    const float dt = static_cast<float>(g_aim.last > 0 ? std::fmin(0.1, t - g_aim.last) : 0.016);
    g_aim.last = t;
    const int n = static_cast<int>(g_eng.skel.parent.size());
    std::vector<int> wmap(n, -1);
    for (size_t i = 0; i < g_eng.rt.write.size(); ++i) { const int b = g_eng.rt.write[i]; if (b >= 0 && b < n) wmap[b] = int(i); }
    for (int sd = 0; sd < 2; ++sd) {
        const bool on = g_aim.on[sd].load() != 0;
        g_aim.w[sd] += (on ? 1.f : -1.f) * dt / 0.15f;             // 0,15 s para entrar/sair
        g_aim.w[sd] = std::fmax(0.f, std::fmin(1.f, g_aim.w[sd]));
        if (g_aim.w[sd] <= 0.001f) continue;
        const int U = g_aim.upper[sd], F = g_aim.fore[sd], H = g_aim.hand[sd];
        if (U < 0 || F < 0 || H < 0 || wmap[U] < 0 || wmap[F] < 0) continue;
        V3 d{g_aim.dir[sd][0].load(), g_aim.dir[sd][1].load(), g_aim.dir[sd][2].load()};
        if (g_aim.flip) { d.x = -d.x; d.y = -d.y; }
        d = norm(d);
        if (len(d) < 0.5f) continue;
        const int P = g_eng.skel.parent[U];
        const Q Wp = P >= 0 ? worldRot(P, wmap) : Q{};
        // ombro: gira o braco ate o eixo dele (do ombro ao cotovelo) apontar para o ponto
        Q Wu = qnorm(mul(Wp, g_eng.out_rot[wmap[U]]));
        const V3 aU = norm(g_eng.skel.bind_pos[F]);
        const Q fixU = from_to(norm(rotate(Wu, aU)), d);
        const Q WuNew = qnorm(mul(fixU, Wu));
        const Q LuNew = qnorm(mul(conj(Wp), WuNew));
        g_eng.out_rot[wmap[U]] = slerp(g_eng.out_rot[wmap[U]], LuNew, g_aim.w[sd]);
        // cotovelo esticado: o antebraco tambem aponta para o ponto
        Wu = qnorm(mul(Wp, g_eng.out_rot[wmap[U]]));
        const Q Wf = qnorm(mul(Wu, g_eng.out_rot[wmap[F]]));
        const V3 aF = norm(g_eng.skel.bind_pos[H]);
        const Q fixF = from_to(norm(rotate(Wf, aF)), d);
        const Q LfNew = qnorm(mul(conj(Wu), qnorm(mul(fixF, Wf))));
        g_eng.out_rot[wmap[F]] = slerp(g_eng.out_rot[wmap[F]], LfNew, g_aim.w[sd] * 0.9f);
    }
}

inline bool prepare_locked(const uint8_t* st, const float* frame, const uint8_t* records) {
    const int n = seh_bone_count(st);
    if (n <= 0 || n > kMaxBones) return false;
    std::vector<float> rot(4 * n), pos(3 * n);
    std::vector<int> parent(n);
    if (!seh_read_bind(st, n, rot.data(), pos.data(), parent.data(), g_eng.parent_of)) return false;

    g_eng.skel.parent = parent;
    g_eng.skel.bind_rot.resize(n);
    g_eng.skel.bind_pos.resize(n);
    for (int b = 0; b < n; ++b) {
        g_eng.skel.bind_rot[b] = {rot[4 * b], rot[4 * b + 1], rot[4 * b + 2], rot[4 * b + 3]};
        g_eng.skel.bind_pos[b] = {pos[3 * b], pos[3 * b + 1], pos[3 * b + 2]};
        if (parent[b] >= b) return false;
    }
    g_eng.skel.entry_bone = g_eng.entry_bone;
    for (int& b : g_eng.skel.entry_bone)
        if (b >= n) b = -1;

    const vip::Clip& clip = g_eng.clips[g_eng.clip_idx];
    if (!g_eng.rt.prepare(clip, g_eng.skel)) return false;

    // Calibrate live facing basis from the current frame
    std::vector<Q> live_lrot = g_eng.skel.bind_rot;
    std::vector<V3> live_lpos = g_eng.skel.bind_pos;
    if (is_valid_frame_ptr(frame) && is_valid_ptr(records)) {
        std::vector<uint8_t> pm(n, 1);
        seh_bone_posed_mask(st, n, pm.data());
        for (int b : g_eng.rt.body_chain) {
            if (b < 0 || b >= n || !pm[b]) continue;
            int ridx = 0;
            if (seh_read_records(records, n, &b, 1, 2, &ridx) && !(ridx & 0x8000)) {
                const Q& bq = g_eng.skel.bind_rot[b];
                const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
                float out[4]{};
                if (seh_read_channel(frame, ridx & 0x7FFF, bind, out, 4))
                    live_lrot[b] = qnorm(Q{out[0], out[1], out[2], out[3]});
            }
        }
    }
    g_eng.rt.configure_grounding(clip, g_eng.skel, {}, live_lrot, live_lpos, false);

    prepareArmAim(clip);
    const size_t wc = g_eng.rt.write.size();
    g_eng.posed_mask.assign(n, 1);
    g_eng.rec_idx.resize(wc);
    g_eng.masked.resize(wc);
    g_eng.readers.resize(wc);
    g_eng.writable.resize(wc);
    g_eng.fallback_lrot.resize(wc);

    char buf[256];
    std::snprintf(buf, sizeof buf, "[Icones-Pose] Calibrated '%s': skel=%d mapped=%d write=%zu",
                  kClipNames[g_eng.clip_idx], n, g_eng.rt.mapped, wc);
    logLine(buf);
    return true;
}

inline uintptr_t on_eval_pose(void* state, float* frame, uint8_t* records, uintptr_t defaults) {
    void* target = g_eng.active_state.load(std::memory_order_acquire);
    if (target && target == state && is_valid_frame_ptr(frame) && is_valid_ptr(records)) {
        std::unique_lock<std::mutex> lk(g_eng.mtx, std::try_to_lock);
        if (lk.owns_lock() && g_eng.active_state.load(std::memory_order_relaxed) == state &&
            g_eng.clip_idx >= 0 && g_eng.clip_idx < kClipCount && !g_eng.failed) {
            if (!g_eng.prepared) {
                if (prepare_locked(static_cast<const uint8_t*>(state), frame, records)) {
                    g_eng.prepared = true;
                } else {
                    g_eng.failed = true;
                }
            }
            if (g_eng.prepared) {
                const double t = now_s();
                float w = 1.0f;
                const double elapsed = t - g_eng.t_start;
                if (elapsed < g_eng.blend_in && g_eng.blend_in > 0.001f) {
                    const float u = static_cast<float>(elapsed / g_eng.blend_in);
                    w = u * u * (3.0f - 2.0f * u);
                }
                if (g_eng.t_stop > 0.0) {
                    const double out_e = t - g_eng.t_stop;
                    if (out_e >= g_eng.blend_out) {
                        g_eng.active_state.store(nullptr, std::memory_order_release);
                        w = 0.0f;
                    } else if (out_e > 0.0 && g_eng.blend_out > 0.001f) {
                        const float u = 1.0f - static_cast<float>(out_e / g_eng.blend_out);
                        w *= u * u * (3.0f - 2.0f * u);
                    }
                }
                if (w > 0.001f) {
                    const vip::Clip& clip = g_eng.clips[g_eng.clip_idx];
                    const int n = static_cast<int>(g_eng.skel.parent.size());
                    const int count = static_cast<int>(g_eng.rt.write.size());
                    seh_bone_posed_mask(static_cast<const uint8_t*>(state), n, g_eng.posed_mask.data());
                    if (seh_read_records(records, n, g_eng.rt.write.data(), count, 2, g_eng.rec_idx.data())) {
                        for (int i = 0; i < count; ++i) g_eng.masked[i] = g_eng.rec_idx[i] & 0x7FFF;
                        seh_count_channel_readers(records, n, 2, g_eng.masked.data(), count, g_eng.readers.data());
                        for (int i = 0; i < count; ++i) {
                            const int b = g_eng.rt.write[i];
                            const bool has_tr = !(g_eng.rec_idx[i] & 0x8000);
                            const bool ok_w = has_tr && b >= 0 && b < n && g_eng.posed_mask[b] && g_eng.readers[i] <= 1;
                            g_eng.writable[i] = ok_w ? 1u : 0u;
                            if (!ok_w) {
                                Q actual = (b >= 0 && b < n) ? g_eng.skel.bind_rot[b] : Q{};
                                if (has_tr && b >= 0 && b < n && g_eng.posed_mask[b]) {
                                    const float bind[4] = {actual.x, actual.y, actual.z, actual.w};
                                    float out[4]{};
                                    if (seh_read_channel(frame, g_eng.masked[i], bind, out, 4))
                                        actual = qnorm(Q{out[0], out[1], out[2], out[3]});
                                }
                                g_eng.fallback_lrot[i] = actual;
                            }
                        }
                        const float anim_t = static_cast<float>(elapsed * double(g_eng.rate));
                        g_eng.rt.evaluate(clip, g_eng.skel, anim_t > 0.0f ? anim_t : 0.0f,
                                          g_eng.out_rot, g_eng.out_pos, nullptr,
                                          g_eng.writable.data(), g_eng.fallback_lrot.data());
                        applyArmAim();
                        for (int i = 0; i < count; ++i) {
                            if (!g_eng.writable[i]) continue;
                            const int b = g_eng.rt.write[i];
                            const Q& bq = g_eng.skel.bind_rot[b];
                            const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
                            const float ours[4] = {g_eng.out_rot[i].x, g_eng.out_rot[i].y, g_eng.out_rot[i].z, g_eng.out_rot[i].w};
                            seh_blend_channel(frame, g_eng.masked[i], bind, ours, w);
                        }
                        ++g_eng.frames_hit;
                    }
                }
            }
        }
    }
    return g_eng.orig_eval_pose(state, frame, records, defaults);
}

inline bool init(HMODULE hMod) {
    if (g_eng.hooked) return true;
    void* gb = getGameBase();
    if (!gb) {
        logLine("[Icones-Pose] ERROR: getGameBase() returned null");
        return false;
    }
    g_eng.base = reinterpret_cast<uint64_t>(gb);

    // Verify all 5 GTA VI 1.0.2.1 signatures before touching a single byte!
    if (!seh_check_sig(g_eng.base, kEvalPoseRva, kEvalPoseSig, sizeof(kEvalPoseSig)) ||
        !seh_check_sig(g_eng.base, kHandleToEntityRva, kHandleToEntitySig, sizeof(kHandleToEntitySig)) ||
        !seh_check_sig(g_eng.base, kPedSkeletonRva, kPedSkeletonSig, sizeof(kPedSkeletonSig)) ||
        !seh_check_sig(g_eng.base, kBoneIndexRva, kBoneIndexSig, sizeof(kBoneIndexSig)) ||
        !seh_check_sig(g_eng.base, kParentOfRva, kParentOfSig, sizeof(kParentOfSig))) {
        logLine("[Icones-Pose] ERROR: GTA VI 1.0.2.1 signature mismatch (skipping pose hook)");
        return false;
    }

    g_eng.handle_to_entity = reinterpret_cast<HandleToEntityFn>(g_eng.base + kHandleToEntityRva);
    g_eng.ped_skeleton     = reinterpret_cast<PedSkeletonFn>(g_eng.base + kPedSkeletonRva);
    g_eng.bone_index       = reinterpret_cast<BoneIndexFn>(g_eng.base + kBoneIndexRva);
    g_eng.parent_of        = reinterpret_cast<ParentOfFn>(g_eng.base + kParentOfRva);

    // Load the .vian clips from the Icones_Anims folder next to Icones.asi
    wchar_t modPath[MAX_PATH]{};
    GetModuleFileNameW(hMod, modPath, MAX_PATH);
    std::wstring dir(modPath);
    const size_t sl = dir.find_last_of(L"\\/");
    if (sl != std::wstring::npos) dir.resize(sl + 1);
    std::wstring animDir = dir + L"Icones_Anims\\";

    int loaded = 0;
    for (int i = 0; i < kClipCount; ++i) {
        std::wstring full = animDir + kClipFiles[i];
        std::string err;
        g_eng.clip_loaded[i] = g_eng.clips[i].load(full.c_str(), err);
        if (g_eng.clip_loaded[i]) ++loaded;
    }

    // Build 19-byte trampoline + install 14-byte absolute jump at eval_pose
    g_eng.hook_target = reinterpret_cast<uint8_t*>(g_eng.base + kEvalPoseRva);
    g_eng.trampoline = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_eng.trampoline) {
        logLine("[Icones-Pose] ERROR: VirtualAlloc failed");
        return false;
    }
    std::memcpy(g_eng.orig_bytes, g_eng.hook_target, kEvalPosePatchLen);
    std::memcpy(g_eng.trampoline, g_eng.orig_bytes, kEvalPosePatchLen);
    // jmp [rip+0] -> hook_target + kEvalPosePatchLen
    const uint64_t retAddr = reinterpret_cast<uint64_t>(g_eng.hook_target + kEvalPosePatchLen);
    g_eng.trampoline[kEvalPosePatchLen + 0] = 0xFF;
    g_eng.trampoline[kEvalPosePatchLen + 1] = 0x25;
    std::memset(g_eng.trampoline + kEvalPosePatchLen + 2, 0, 4);
    std::memcpy(g_eng.trampoline + kEvalPosePatchLen + 6, &retAddr, 8);
    g_eng.orig_eval_pose = reinterpret_cast<EvalPoseFn>(g_eng.trampoline);

    DWORD oldProt = 0;
    if (!VirtualProtect(g_eng.hook_target, kEvalPosePatchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
        VirtualFree(g_eng.trampoline, 0, MEM_RELEASE);
        g_eng.trampoline = nullptr;
        logLine("[Icones-Pose] ERROR: VirtualProtect failed");
        return false;
    }
    uint8_t patch[kEvalPosePatchLen];
    std::memset(patch, 0x90, sizeof(patch));
    const uint64_t dstAddr = reinterpret_cast<uint64_t>(&on_eval_pose);
    patch[0] = 0xFF;
    patch[1] = 0x25;
    std::memset(patch + 2, 0, 4);
    std::memcpy(patch + 6, &dstAddr, 8);
    std::memcpy(g_eng.hook_target, patch, kEvalPosePatchLen);
    DWORD dummy = 0;
    VirtualProtect(g_eng.hook_target, kEvalPosePatchLen, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), g_eng.hook_target, kEvalPosePatchLen);
    FlushInstructionCache(GetCurrentProcess(), g_eng.trampoline, 64);

    g_eng.hooked = true;
    char buf[160];
    std::snprintf(buf, sizeof buf, "[Icones-Pose] Motor de pose 3D ATIVO! eval_pose hooked (0x%llX), %d/%d clips .vian carregados",
                  (unsigned long long)(g_eng.base + kEvalPoseRva), loaded, kClipCount);
    logLine(buf);
    return true;
}

inline void shutdown() {
    g_eng.active_state.store(nullptr, std::memory_order_release);
    if (g_eng.hooked && g_eng.hook_target) {
        DWORD oldProt = 0;
        if (VirtualProtect(g_eng.hook_target, kEvalPosePatchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            std::memcpy(g_eng.hook_target, g_eng.orig_bytes, kEvalPosePatchLen);
            DWORD dummy = 0;
            VirtualProtect(g_eng.hook_target, kEvalPosePatchLen, oldProt, &dummy);
            FlushInstructionCache(GetCurrentProcess(), g_eng.hook_target, kEvalPosePatchLen);
        }
        g_eng.hooked = false;
        // Brief pause so any in-flight pose thread exits on_eval_pose before DLL unloads
        Sleep(20);
        if (g_eng.trampoline) {
            VirtualFree(g_eng.trampoline, 0, MEM_RELEASE);
            g_eng.trampoline = nullptr;
        }
    }
}

// ---- Tamanho do personagem (tecnica do Modmee Character Editor, GPL-3.0): o jogo guarda "tamanho - 1" nos dois
// campos livres da matriz do ped (+0x5C e +0x6C) e em mais 3 copias; precisa ser reescrito sempre (o jogo devolve).
inline bool seh_write_size(uint8_t* ped, float want) {
    __try {
        if (!is_valid_ptr(ped)) return false;
        const float* pm = reinterpret_cast<const float*>(ped + 0x40);
        uint8_t* oa = *reinterpret_cast<uint8_t**>(ped + 0x28);
        uint8_t* ob = *reinterpret_cast<uint8_t**>(ped + 0x38);
        uint8_t* mats[4] = {ped + 0x40, is_valid_ptr(oa) ? oa + 0x160 : nullptr, is_valid_ptr(oa) ? oa + 0x1E0 : nullptr,
                            is_valid_ptr(ob) ? ob + 0x50 : nullptr};
        bool wrote = false;
        for (uint8_t* mt : mats) {
            if (!mt) continue;
            float* m = reinterpret_cast<float*>(mt);
            const float w1 = m[7], w2 = m[11];
            if (!std::isfinite(w1) || !std::isfinite(w2) || std::fabs(w1) > 0.3f || std::fabs(w2) > 0.3f || std::fabs(w1 - w2) > 1e-5f) continue;
            if (std::fabs(m[12] - pm[12]) > 1.f || std::fabs(m[13] - pm[13]) > 1.f || std::fabs(m[14] - pm[14]) > 1.f) continue;
            if (std::fabs(w1 - want) < 1e-5f) continue;
            m[7] = want; m[11] = want; wrote = true;
        }
        return wrote;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
inline bool setPedSize(Ped p, float size) {
    if (!g_eng.handle_to_entity) return false;
    uint8_t handle[16]{};
    std::memcpy(handle, &p, 16);
    void* ped = seh_handle_to_entity(g_eng.handle_to_entity, handle);
    return ped && seh_write_size(static_cast<uint8_t*>(ped), size - 1.0f);
}

inline bool play(Ped p, int clipIdx, float rate = 1.0f) {
    if (!g_eng.hooked || clipIdx < 0 || clipIdx >= kClipCount || !g_eng.clip_loaded[clipIdx]) return false;
    uint8_t handle[16]{};
    std::memcpy(handle, &p, 16);
    void* ped = seh_handle_to_entity(g_eng.handle_to_entity, handle);
    if (!ped) return false;
    void* state = seh_ped_skeleton(g_eng.ped_skeleton, ped);
    if (!state) return false;

    const vip::Clip& clip = g_eng.clips[clipIdx];
    std::vector<int> ebones(clip.entries.size(), -1);
    for (size_t i = 0; i < clip.entries.size(); ++i) {
        ebones[i] = seh_bone_index(g_eng.bone_index, ped, clip.entries[i].tag);
    }

    {
        std::lock_guard<std::mutex> lk(g_eng.mtx);
        g_eng.entry_bone = std::move(ebones);
        g_eng.clip_idx   = clipIdx;
        g_eng.loop       = clip.loop;
        g_eng.rate       = rate;
        g_eng.t_start    = now_s();
        g_eng.t_stop     = 0.0;
        g_eng.prepared   = false;
        g_eng.failed     = false;
        g_eng.frames_hit = 0;
        g_eng.active_state.store(state, std::memory_order_release);
    }
    char buf[160];
    std::snprintf(buf, sizeof buf, "[Icones-Pose] Playing '%s' (rate=%.2f, loop=%d, state=0x%llX)",
                  kClipNames[clipIdx], rate, clip.loop ? 1 : 0, (unsigned long long)reinterpret_cast<uintptr_t>(state));
    logLine(buf);
    return true;
}

inline void stop() {
    if (!g_eng.active_state.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lk(g_eng.mtx);
    if (g_eng.t_stop == 0.0) {
        g_eng.t_stop = now_s();
    }
}

inline void stopImmediate() {
    g_eng.active_state.store(nullptr, std::memory_order_release);
}

inline bool isActive() {
    return g_eng.active_state.load(std::memory_order_acquire) != nullptr;
}

inline int currentClip() {
    if (!isActive()) return -1;
    std::lock_guard<std::mutex> lk(g_eng.mtx);
    return g_eng.clip_idx;
}

inline bool isClipFinished() {
    if (!isActive()) return true;
    std::lock_guard<std::mutex> lk(g_eng.mtx);
    if (g_eng.clip_idx < 0 || g_eng.clip_idx >= kClipCount) return true;
    if (g_eng.loop) return false;
    const double dur = double(g_eng.clips[g_eng.clip_idx].duration());
    const double elapsed = (now_s() - g_eng.t_start) * double(g_eng.rate);
    return elapsed >= (dur > 0.08 ? dur - 0.05 : dur);
}

} // namespace miranha_pose
