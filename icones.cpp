// Icones v6.1: Pack unificado de personagens iconicos + Motor Real de Pose 3D (eval_pose hook) + Fisica 60Hz do Homem-Aranha!
// Personagens incluidos (cada um no seu ped dedicado):
//   - Homem-Aranha 2004 (Sam Raimi) : ex_dtchdt_m_00 (0x1E6090B73399F358) -> poderes + animacoes Mixamo ativados automaticamente!
//   - Davy Jones                    : ex_dtchdt_m_03 (0xB22B015C4EDEAA90)
//   - Alien                         : css_ufoara_m_00
//
// Controles (DualSense/DS4/Switch via ViceHook SDL3 getPadState + Xbox XInput + Teclado):
//   - Balanco de Teia : Mirar num predio e segurar R1 / RB / E
//   - Puxao De Teia   : L1+R1 (LB+RB) / Q
//   - Atirar Teia NPC : B (Xbox) / Circulo (PS) / G (1o tiro atordoa, 2o prende na parede/chao!)
//   - Super Pulo      : A (Xbox) / X (PS) / Quadrado / Espaco / F (1x no chao ou na parede)
//   - Escalar Paredes : Automatico ao encostar/pular em paredes! (R2/RT/Shift corre na parede)
#define NOMINMAX
#include "kerosene_addon.h"

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <string>
#include <windows.h>

#include "natives.h"
#include "main.h"
#include "miranha_pose.hpp"

namespace {
const KeroseneApiV1* g_api = nullptr;
HMODULE g_hMod = nullptr;

struct AnimEntry {
    const char* label;
    int         clipIdx;
    float       rate;
    bool        loop;
};

constexpr AnimEntry kAnims[] = {
    {"Comecar Balanco",        0, 1.20f, false}, // 0: start_swinging.vian (Mixamo)
    {"Balancando",             1, 1.00f, true }, // 1: swinging.vian (Mixamo loop)
    {"Soltar E Pousar",        2, 1.15f, false}, // 2: swing_to_land.vian (Mixamo trimmed)
    {"Escalando Parede",       3, 1.30f, true }, // 3: low_crawl.vian (Mixamo vertical wall)
    {"Bater Na Parede",        4, 1.10f, false}, // 4: wall_crash.vian (Mixamo)
    {"Mortal De Frente (Flip)",5, 1.15f, false}, // 5: front_flip.vian (360 flip -> air_pose)
    {"Pose Aerea (Miranha)",   6, 1.00f, true }, // 6: air_pose.vian (loop mid-air glide)
    {"Parado Na Parede",       7, 1.00f, true }, // 7: wall_idle.vian (loop wall cling)
};
constexpr int kAnimCount = 8;
constexpr int kMenuAnimCount = 6;
const char* const kAnimLabels[] = {
    "Comecar Balanco",
    "Balancando",
    "Soltar E Pousar",
    "Escalando Parede",
    "Bater Na Parede",
    "Mortal De Frente (Flip)",
};

constexpr int kAnimStartSwing = 0;
constexpr int kAnimSwingLoop  = 1;
constexpr int kAnimSwingLand  = 2;
constexpr int kAnimWallCrawl  = 3;
constexpr int kAnimWallCrash  = 4;
constexpr int kAnimFrontFlip  = 5;
constexpr int kAnimAirPose    = 6;
constexpr int kAnimWallIdle   = 7;

int g_swingAnimIdx = 1;  // 1 = Balancando (com Comecar Balanco na entrada!)
int g_jumpAnimIdx  = 5;  // 5 = Mortal De Frente (Flip)!
double g_swingStartTime = 0.0;
bool g_swingLoopSwitched = false;
double g_crashEndTime = 0.0;

void requestAllAnimDicts() {
    miranha_pose::init(g_hMod);
}

bool playScriptedAnim(Ped p, int animIdx, float /*startPhase*/ = 0.0f) {
    if (animIdx < 0 || animIdx >= kAnimCount) return false;
    const AnimEntry& a = kAnims[animIdx];
    return miranha_pose::play(p, a.clipIdx, a.rate);
}

void stopCurrentAnim(Ped /*p*/) {
    miranha_pose::stop();
}

// ---- MurmurHash3 x64_128 ----
uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
uint64_t fmix64(uint64_t k) {
    k ^= k >> 33; k *= 0xff51afd7ed558ccdull; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull; k ^= k >> 33;
    return k;
}
uint64_t modelKey(const char* name) {
    std::string s(name);
    for (char& ch : s) ch = char(tolower((unsigned char)ch));
    const uint8_t* d = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size(), nb = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    for (size_t i = 0; i < nb; i++) {
        uint64_t k1, k2;
        memcpy(&k1, d + i * 16, 8);
        memcpy(&k2, d + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* t = d + nb * 16;
    const size_t rem = len & 15;
    uint64_t k1 = 0, k2 = 0;
    for (size_t i = rem; i > 8; i--) k2 ^= uint64_t(t[i - 1]) << ((i - 9) * 8);
    if (rem > 8) { k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; }
    for (size_t i = rem < 8 ? rem : 8; i > 0; i--) k1 ^= uint64_t(t[i - 1]) << ((i - 1) * 8);
    if (rem > 0) { k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; }
    h1 ^= len; h2 ^= len;
    h1 += h2; h2 += h1;
    h1 = fmix64(h1); h2 = fmix64(h2);
    return h1 + h2;
}

// ---- XInput dinamico ----
struct XInputGamepad {
    WORD  wButtons;
    BYTE  bLeftTrigger;
    BYTE  bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
};
struct XInputState {
    DWORD         dwPacketNumber;
    XInputGamepad Gamepad;
};
using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XInputState*);
XInputGetStateFn g_xinputGetState = nullptr;
bool g_xinputInit = false;

constexpr WORD XBTN_LB      = 0x0100;
constexpr WORD XBTN_RB      = 0x0200;
constexpr WORD XBTN_A       = 0x1000;
constexpr WORD XBTN_B       = 0x2000;  // B (Xbox) / Circulo (PS): Atirar Teia nas pessoas!
constexpr WORD XBTN_X       = 0x4000;  // Quadrado no PlayStation: o botao de PULAR do jogo

void initXInput() {
    if (g_xinputInit) return;
    g_xinputInit = true;
    const char* dlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
    for (const char* d : dlls) {
        HMODULE h = LoadLibraryA(d);
        if (h) {
            g_xinputGetState = reinterpret_cast<XInputGetStateFn>(GetProcAddress(h, "XInputGetState"));
            if (g_xinputGetState) break;
        }
    }
}

struct PadInput {
    bool  swingHeld   = false;
    bool  zipHeld     = false;
    bool  webShotHeld = false;
    bool  jumpKey     = false;
    bool  aHeld       = false;
    bool  climbHeld   = false;
    float stickX      = 0.f;
    float stickY      = 0.f;
};

PadInput readInput() {
    initXInput();
    PadInput in{};
    if (GetAsyncKeyState('E') & 0x8000) in.swingHeld = true;
    if (GetAsyncKeyState('Q') & 0x8000) in.zipHeld = true;
    if (GetAsyncKeyState('G') & 0x8000) in.webShotHeld = true;
    if (GetAsyncKeyState('F') & 0x8000) in.jumpKey = true;
    if (GetAsyncKeyState(VK_SPACE) & 0x8000) in.jumpKey = true;
    if ((GetAsyncKeyState(VK_LSHIFT) & 0x8000) || (GetAsyncKeyState('C') & 0x8000)) in.climbHeld = true;
    if (GetAsyncKeyState('W') & 0x8000) in.stickY += 1.f;
    if (GetAsyncKeyState('S') & 0x8000) in.stickY -= 1.f;
    if (GetAsyncKeyState('D') & 0x8000) in.stickX += 1.f;
    if (GetAsyncKeyState('A') & 0x8000) in.stickX -= 1.f;

    // 1. Prefer ViceHook getPadState() — merges SDL3 (DualSense/DS4/Switch) + XInput pads!
    static VhPad lastPad{};
    static ULONGLONG lastPadMs = 0;
    VhPad vp{};
    bool gotPad = (getPadState(&vp) != FALSE);
    if (gotPad) { lastPad = vp; lastPadMs = GetTickCount64(); }
    else if (lastPadMs && GetTickCount64() - lastPadMs < 250) { vp = lastPad; gotPad = true; }
    if (gotPad) {
        const WORD b = vp.buttons;
        const bool lb = (b & XBTN_LB) != 0;
        const bool rb = (b & XBTN_RB) != 0;
        if (lb && rb) in.zipHeld = true;       // L1 + R1 = Web Zip (igual Marvel's Spider-Man!)
        else if (rb)  in.swingHeld = true;     // R1 / RB = Web Swing
        if (b & XBTN_B) in.webShotHeld = true; // B / Circulo = Atirar Teia nas pessoas!
        if (b & XBTN_X) in.jumpKey = true;     // X (Xbox) / Quadrado (PS)
        if (b & XBTN_A) in.aHeld = true;       // A (Xbox) / X (PS)
        if (vp.rightTrigger > 75) in.climbHeld = true; // R2 / RT = correr na parede
        const float lx = float(vp.thumbLX) / 32767.f;
        const float ly = float(vp.thumbLY) / 32767.f;
        if (fabsf(lx) > 0.18f) in.stickX = lx;
        if (fabsf(ly) > 0.18f) in.stickY = ly;
    } else if (g_xinputGetState) {
        for (DWORD i = 0; i < 4; ++i) {
            XInputState st{};
            if (g_xinputGetState(i, &st) == ERROR_SUCCESS) {
                const WORD b = st.Gamepad.wButtons;
                const bool lb = (b & XBTN_LB) != 0;
                const bool rb = (b & XBTN_RB) != 0;
                if (lb && rb) in.zipHeld = true;
                else if (rb)  in.swingHeld = true;
                if (b & XBTN_B) in.webShotHeld = true;
                if (b & XBTN_X) in.jumpKey = true;
                if (b & XBTN_A) in.aHeld = true;
                if (st.Gamepad.bRightTrigger > 75) in.climbHeld = true;
                float lx = float(st.Gamepad.sThumbLX) / 32767.f;
                float ly = float(st.Gamepad.sThumbLY) / 32767.f;
                if (fabsf(lx) > 0.18f) in.stickX = lx;
                if (fabsf(ly) > 0.18f) in.stickY = ly;
                break;
            }
        }
    }
    return in;
}

// ---- Utilidades vetoriais & camera ----
Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }
Vector3 vadd(Vector3 a, Vector3 b) { return vec(a.x + b.x, a.y + b.y, a.z + b.z); }
Vector3 vsub(Vector3 a, Vector3 b) { return vec(a.x - b.x, a.y - b.y, a.z - b.z); }
Vector3 vmul(Vector3 a, float s)   { return vec(a.x * s, a.y * s, a.z * s); }
float   vdot(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float   vlen(Vector3 a)            { return sqrtf(vdot(a, a)); }
Vector3 vnorm(Vector3 a) {
    const float l = vlen(a);
    return l > 1e-4f ? vmul(a, 1.0f / l) : vec(0.f, 1.f, 0.f);
}
float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vector3 pos(Entity e) { return ENTITY::GET_ENTITY_COORDS(e, TRUE); }
void note(const char* t) { g_api->notify(g_api->context, t); }

void deletePedSafe(Ped p) {
    if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) return;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
    alignas(16) Entity cell = p;
    ENTITY::DELETE_ENTITY(Any(reinterpret_cast<uintptr_t>(&cell)));
}

Vector3 dirFrom(Vector3 r, float k) {
    const float px = r.x * k, yz = r.z * k;
    return vec(-sinf(yz) * cosf(px), cosf(yz) * cosf(px), sinf(px));
}
int g_degVotes = 0, g_radVotes = 0;
Vector3 camDir() {
    const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const Vector3 dd = dirFrom(rot, 0.01745329252f), dr = dirFrom(rot, 1.0f);
    if (g_degVotes < 30 && g_radVotes < 30) {
        const Vector3 c = CAM::GET_GAMEPLAY_CAM_COORD(), p = pos(me());
        const Vector3 d = vnorm(vec(p.x - c.x, p.y - c.y, p.z + 0.4f - c.z));
        const float sd = vdot(dd, d), sr = vdot(dr, d);
        if (sd > sr + 0.2f) g_degVotes++;
        else if (sr > sd + 0.2f) g_radVotes++;
    }
    return g_radVotes > g_degVotes ? dr : dd;
}

bool raycast(Vector3 from, Vector3 to, Vector3* outHit, Vector3* outNormal = nullptr, Entity* outEnt = nullptr) {
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, me(), 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);
    if (st != 2 || !(hit[0] & 0xFF)) return false;
    if (outHit) memcpy(outHit, end, sizeof(Vector3));
    if (outNormal) memcpy(outNormal, normal, sizeof(Vector3));
    if (outEnt) memcpy(outEnt, ent, sizeof(Entity));
    return true;
}

bool groundZ(Vector3 at, float* z) {
    alignas(16) float found[4] = {}, normal[4] = {};
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal))) return false;
    *z = found[0];
    return true;
}

// ---- Sistema de Icones ----
constexpr uint64_t kChangePlayerPed = 0x0AB768C90340657Cull;
constexpr uint64_t kKeyMiranha      = 0x1E6090B73399F358ull;  // ex_dtchdt_m_00 (Homem-Aranha 2004 Sam Raimi)
constexpr uint64_t kKeyDavy         = 0xB22B015C4EDEAA90ull;  // ex_dtchdt_m_03 (Davy Jones 3D)

struct IconeDef {
    const char* nome;
    const char* modelName;
    uint64_t    key;
    bool        autoWebPowers;
    float       size = 1.0f;   // 1 = altura normal; 1.15 = 15% maior (Master Chief)
};

const IconeDef kIcones[] = {
    {"Homem-Aranha (Sam Raimi)", "ex_dtchdt_m_00", kKeyMiranha, true},
    {"Davy Jones",               "ex_dtchdt_m_03", kKeyDavy,    false},
    {"Ghost",                    "css_ufoara_m_00", 0,          false},
    {"Master Chief",             "ex_dtchdt_m_02", 0,           false, 1.15f},
};
float g_activeSize = 1.0f;

Ped g_origPed{}, g_activeIconPed{};
const char* g_activeIconName = "Normal (Jason / Lucia)";

// ---- Estado & Configuracoes dos Poderes de Teia ----
bool  g_powers     = false;
bool  g_skyWeb     = false;
bool  g_visualWeb  = true;
bool  g_wallClimb  = true;
float g_swingBoost = 28.0f;
float g_jumpPower  = 24.0f;
float g_webRange   = 110.0f;

enum class MoveMode { Ground, Swing, Zip, AirArc, Climb };
MoveMode g_mode         = MoveMode::Ground;
bool     g_swingRealHit = false;
Vector3  g_anchor       = {};
float    g_ropeLen      = 25.0f;
Vector3  g_zipTarget    = {};
double   g_zipEndTime   = 0.0;
double   g_airStartTime = 0.0;
bool     g_animStarted  = false;
Vector3  g_wallNormal   = {};
double   g_wallJumpCd   = 0.0;
bool     g_wallMoving   = false;

Vector3  g_pos          = {};
Vector3  g_vel          = {};
double   g_now          = 0.0;
double   g_jumpCd       = 0.0;
double   g_zipCd        = 0.0;
double   g_webShotCd    = 0.0;
double   g_aHoldTime    = 0.0;
double   g_lastATap     = -10.0;
bool     g_prevSwingIn  = false;
bool     g_prevZipIn    = false;
bool     g_prevWebShot  = false;
bool     g_prevJumpKey  = false;
bool     g_prevAHeld    = false;
KeroItem g_powersItem{};

// ---- Sistema de Atirar Teia nos NPCs (Web-Shooter) ----
struct WebBolt {
    bool    active  = false;
    Vector3 from    = {};
    Vector3 to      = {};
    double  endTime = 0.0;
};
struct WebbedNpc {
    bool    active       = false;
    Ped     ped          = {};
    int     hits         = 0;
    bool    pinnedToWall = false;
    Vector3 wallNormal   = {};
    double  endTime      = 0.0;
};
constexpr int kMaxWebBolts  = 8;
constexpr int kMaxWebbedNpc = 24;
WebBolt   g_webBolts[kMaxWebBolts]{};
WebbedNpc g_webbed[kMaxWebbedNpc]{};

bool takeControl(const Ped& p) {
    vh::invoke<uint64_t>(kChangePlayerPed, PLAYER::GET_PLAYER_INDEX(), p, TRUE, FALSE, FALSE);
    for (int i = 0; i < 30; ++i) {
        if (PLAYER::PLAYER_PED_ID() == p) return true;
        WAIT(50);
    }
    return PLAYER::PLAYER_PED_ID() == p;
}

void enterGround(Ped p) {
    if (g_mode != MoveMode::Ground) {
        g_mode = MoveMode::Ground;
        g_animStarted = false;
        ENTITY::SET_ENTITY_HAS_GRAVITY(p, TRUE);
        PED::SET_PED_GRAVITY(p, TRUE);
        stopCurrentAnim(p);
        ENTITY::SET_ENTITY_VELOCITY(p, vec(0.f, 0.f, 0.f));
    }
}

void KEROSENE_CALL jobVirarIcone(void* user) {
    const int idx = static_cast<int>(reinterpret_cast<intptr_t>(user));
    const IconeDef& ic = kIcones[idx];
    const uint64_t key = ic.key ? ic.key : modelKey(ic.modelName);

    const Ped cur = me();
    const Vector3 at = pos(cur);
    const float hd = ENTITY::GET_ENTITY_HEADING(cur);

    const bool alreadyTransformed = g_activeIconPed.valid() && ENTITY::DOES_ENTITY_EXIST(g_activeIconPed) && cur == g_activeIconPed;
    Ped oldIconPed = alreadyTransformed ? g_activeIconPed : Ped{};
    if (!alreadyTransformed) g_origPed = cur;

    Ped sp{};
    if (!spawnPed(key, vec(at.x, at.y, at.z), hd, &sp) || !sp.valid()) {
        char msg[128];
        snprintf(msg, sizeof msg, "Icones: o jogo nao criou %s", ic.nome);
        note(msg);
        return;
    }
    ENTITY::SET_ENTITY_VISIBLE(sp, TRUE);
    if (!takeControl(sp)) {
        deletePedSafe(sp);
        note("Icones: nao consegui passar o controle");
        return;
    }

    if (!alreadyTransformed && g_origPed.valid() && ENTITY::DOES_ENTITY_EXIST(g_origPed)) {
        ENTITY::SET_ENTITY_VISIBLE(g_origPed, FALSE);
        ENTITY::SET_ENTITY_COLLISION(g_origPed, FALSE, FALSE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(g_origPed, TRUE);
    } else if (oldIconPed.valid() && oldIconPed != sp) {
        deletePedSafe(oldIconPed);
    }

    g_activeIconPed = sp;
    g_activeSize = ic.size;
    g_activeIconName = ic.nome;
    g_mode = MoveMode::Ground;
    g_animStarted = false;

    if (ic.autoWebPowers) {
        g_powers = true;
        if (g_powersItem) g_api->item_set_toggle(g_api->context, g_powersItem, 1);
        ENTITY::SET_ENTITY_INVINCIBLE(sp, TRUE);
        PED::SET_PED_CAN_RAGDOLL(sp, FALSE);
        miranha_pose::stopImmediate();
        miranha_pose::init(g_hMod);
        note("Homem-Aranha ativado! Mira+RB/E=Teia | LB+RB/Q=Zip | A/X/Espaco=Super Pulo | Parede=Auto-Escalar");
    } else {
        miranha_pose::stopImmediate();
        g_powers = false;
        if (g_powersItem) g_api->item_set_toggle(g_api->context, g_powersItem, 0);
        ENTITY::SET_ENTITY_INVINCIBLE(sp, FALSE);
        PED::SET_PED_CAN_RAGDOLL(sp, TRUE);
        char msg[128];
        snprintf(msg, sizeof msg, "Voce virou: %s!", ic.nome);
        note(msg);
    }
}

void KEROSENE_CALL jobVoltarNormal(void*) {
    g_activeSize = 1.0f;
    miranha_pose::stopImmediate();
    const Ped cur = me();
    if (cur.valid() && ENTITY::DOES_ENTITY_EXIST(cur)) enterGround(cur);
    if (!g_origPed.valid() || !ENTITY::DOES_ENTITY_EXIST(g_origPed)) {
        note("Icones: voce ja esta no personagem normal");
        return;
    }
    const Vector3 at = pos(cur);
    ENTITY::FREEZE_ENTITY_POSITION(g_origPed, FALSE);
    ENTITY::SET_ENTITY_COLLISION(g_origPed, TRUE, TRUE, FALSE);
    ENTITY::SET_ENTITY_COORDS(g_origPed, at, FALSE, FALSE, FALSE, FALSE, 0.f);
    ENTITY::SET_ENTITY_VISIBLE(g_origPed, TRUE);
    if (takeControl(g_origPed) && g_activeIconPed.valid() && ENTITY::DOES_ENTITY_EXIST(g_activeIconPed)) {
        deletePedSafe(g_activeIconPed);
    }
    g_activeIconPed = Ped{};
    g_activeIconName = "Normal (Jason / Lucia)";
    g_powers = false;
    if (g_powersItem) g_api->item_set_toggle(g_api->context, g_powersItem, 0);
    ENTITY::SET_ENTITY_INVINCIBLE(g_origPed, FALSE);
    PED::SET_PED_CAN_RAGDOLL(g_origPed, TRUE);
    note("De volta ao personagem normal!");
}

// ---- Desenho da Teia Visual 3D ----
void drawWebLine(Vector3 handPos, Vector3 anchorPos, bool isZip) {
    if (!g_visualWeb) return;
    // Teia branca de verdade: projeta pontos da mao ate a ancora na tela e desenha um traco continuo
    // (overlay do ViceHook; o jogo nao tem native de desenhar linha). Mais o brilho de antes no ponto de impacto.
    const int steps = 48;
    float px = -1, py = -1;
    for (int i = 0; i <= steps; ++i) {
        const float t = float(i) / float(steps);
        const Vector3 w = vadd(handPos, vmul(vsub(anchorPos, handPos), t));
        alignas(16) float sx = 0, sy = 0;
        if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(w, Any(reinterpret_cast<uintptr_t>(&sx)), Any(reinterpret_cast<uintptr_t>(&sy)))) { px = -1; continue; }
        if (px >= 0) {
            // preenche entre o ponto anterior e este com quadradinhos de ~2 px
            const float dx = sx - px, dy = sy - py;
            const int n = 1 + int(sqrtf(dx * dx * 2560.f * 2560.f + dy * dy * 1440.f * 1440.f) / 2.f);
            for (int k = 0; k < n && k < 200; ++k) {
                const float u = float(k) / float(n);
                drawRect(px + dx * u - 0.0003f, py + dy * u - 0.0005f, 0.0006f, 0.0011f, isZip ? 0xFFFFFFF0u : 0xF4F7FFE0u);
            }
        }
        px = sx; py = sy;
    }
}
// mao esquerda (para o puxao em "V" com as duas maos, como no video)
Vector3 leftHandPos(Ped p, Vector3 fallback) {
    static int idx = -2;
    if (idx == -2) {
        uint32_t h = 0; for (const char* q = "SKEL_L_Hand"; *q; ++q) { h += uint8_t(tolower(*q)); h += h << 10; h ^= h >> 6; }
        h += h << 3; h ^= h >> 11; h += h << 15;
        idx = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(p, int(h));
    }
    if (idx >= 0) {
        const Vector3 hp = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(p, idx);
        if (fabsf(hp.x) + fabsf(hp.y) > 1.f) return hp;
    }
    return fallback;
}

// ---- Mira de Teia no Centro da Tela (0.5, 0.5) ----
void drawWebReticle(bool canSwing, bool canZip, bool canWebNpc) {
    const float cx = 0.5f, cy = 0.5f;
    // Cores RGBA em uint32_t (0xRRGGBBAA): Vermelho/Rosa = NPC na mira! Ciano = Predio Swing! Dourado = Zip!
    const uint32_t col = canWebNpc ? 0xFF4060FFu : (canSwing ? 0x48F5FFFFu : (canZip ? 0xFFE066EEu : 0xFFFFFF55u));
    const float gap = (canSwing || canWebNpc) ? 0.0055f : 0.0075f;
    const float len = (canSwing || canWebNpc) ? 0.0075f : 0.0050f;
    const float thX = 0.0014f;
    const float thY = 0.0024f;
    // Ponto central
    drawRect(cx - 0.0014f, cy - 0.0024f, 0.0028f, 0.0048f, col);
    // 4 tracos da mira (Cima, Baixo, Esquerda, Direita)
    drawRect(cx - gap - len, cy - thY * 0.5f, len, thY, col);
    drawRect(cx + gap,       cy - thY * 0.5f, len, thY, col);
    drawRect(cx - thX * 0.5f, cy - gap * 1.78f - len * 1.78f, thX, len * 1.78f, col);
    drawRect(cx - thX * 0.5f, cy + gap * 1.78f,               thX, len * 1.78f, col);
    // Moldura extra quando travado num predio (Swing) ou NPC (Web-Shooter)!
    if (canSwing || canWebNpc) {
        const uint32_t bCol = canWebNpc ? 0xFF6080FFu : 0xFFFFFFFFu;
        const float r = 0.014f;
        const float ry = r * 1.78f;
        const float b = 0.0045f;
        const float by = b * 1.78f;
        drawRect(cx - r, cy - ry, b, thY, bCol);
        drawRect(cx - r, cy - ry, thX, by, bCol);
        drawRect(cx + r - b, cy - ry, b, thY, bCol);
        drawRect(cx + r - thX, cy - ry, thX, by, bCol);
        drawRect(cx - r, cy + ry - thY, b, thY, bCol);
        drawRect(cx - r, cy + ry - by, thX, by, bCol);
        drawRect(cx + r - b, cy + ry - thY, b, thY, bCol);
        drawRect(cx + r - thX, cy + ry - by, thX, by, bCol);
    }
}

// ---- Marcador no ponto exato onde a teia vai grudar (como o Spider-Man da Marvel) ----
void drawAnchorMarker(Vector3 pt, float dist, bool aimed, double nowSec) {
    (void)dist; (void)nowSec;
    alignas(16) float sx = 0, sy = 0;
    if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(pt, Any(reinterpret_cast<uintptr_t>(&sx)), Any(reinterpret_cast<uintptr_t>(&sy)))) return;
    if (sx < 0.f || sx > 1.f || sy < 0.f || sy > 1.f) return;
    const float r = 0.0095f, aspect = 16.f / 9.f;
    const uint32_t col = aimed ? 0xFFFFFFF0u : 0xFFFFFFB0u;
    for (int i = 0; i < 40; ++i) {   // anel fino
        const float a = 6.2831853f * float(i) / 40.f;
        drawRect(sx + cosf(a) * r / aspect - 0.0003f, sy + sinf(a) * r - 0.0005f, 0.0006f, 0.0011f, col);
    }
    drawRect(sx - 0.0005f, sy - 0.0009f, 0.0010f, 0.0018f, col);   // ponto no meio
}

// ---- Som da teia ("thwip"): sintetizado aqui (som proprio, sem arquivo de ninguem) e tocado em memoria ----
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
std::vector<uint8_t> g_thwip[3];  // 0 balanco, 1 puxao (mais grave e longo), 2 tiro (curto e agudo)
void makeThwips() {
    // Chiado de ar num filtro passa-banda que varre do agudo pro grave + uma batidinha no inicio ("thw-ip")
    const int rate = 44100;
    const struct { float dur, fHi, fLo, q, thump, vol; } kind[3] = {{0.17f, 7000.f, 1300.f, 3.2f, 0.35f, 0.70f},   // balanco
                                                                  {0.24f, 5200.f, 700.f, 2.6f, 0.50f, 0.75f},    // puxao
                                                                  {0.11f, 8500.f, 2200.f, 3.8f, 0.25f, 0.60f}};  // tiro
    for (int k = 0; k < 3; ++k) {
        const int n = int(kind[k].dur * rate);
        std::vector<int16_t> pcm(static_cast<size_t>(n));
        uint32_t seed = 0xC0FFEEu + uint32_t(k) * 7919u;
        float low = 0.f, band = 0.f, tph = 0.f, peak = 1e-6f;
        std::vector<float> tmp(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const float t = float(i) / rate, u = t / kind[k].dur;
            seed = seed * 1664525u + 1013904223u;
            const float wn = (float((seed >> 9) & 0xFFFF) / 32768.f) - 1.f;
            const float fc = kind[k].fLo + (kind[k].fHi - kind[k].fLo) * powf(1.f - u, 2.2f);  // varre do agudo pro grave
            const float f = 2.f * sinf(3.14159265f * fc / rate), qd = 1.f / kind[k].q;          // filtro de estado variavel
            const float high = wn - low - qd * band;
            band += f * high; low += f * band;
            const float att = fminf(1.f, t / 0.0025f);
            const float env = att * powf(1.f - u, 2.6f);
            tph += 6.2831853f * (180.f - 90.f * u) / rate;                                    // batidinha grave curta
            const float th = sinf(tph) * expf(-t / 0.018f) * kind[k].thump;
            const float v = band * env + th;
            tmp[size_t(i)] = v; peak = fmaxf(peak, fabsf(v));
        }
        for (int i = 0; i < n; ++i) pcm[size_t(i)] = int16_t(tmp[size_t(i)] / peak * kind[k].vol * 30000.f);
        std::vector<uint8_t>& w = g_thwip[k];
        const uint32_t dataBytes = uint32_t(n * 2);
        auto u32 = [&](uint32_t v) { for (int bb = 0; bb < 4; ++bb) w.push_back(uint8_t(v >> (8 * bb))); };
        auto u16 = [&](uint16_t v) { w.push_back(uint8_t(v)); w.push_back(uint8_t(v >> 8)); };
        w.insert(w.end(), {'R', 'I', 'F', 'F'}); u32(36 + dataBytes); w.insert(w.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
        u32(16); u16(1); u16(1); u32(uint32_t(rate)); u32(uint32_t(rate * 2)); u16(2); u16(16);
        w.insert(w.end(), {'d', 'a', 't', 'a'}); u32(dataBytes);
        const uint8_t* bp = reinterpret_cast<const uint8_t*>(pcm.data());
        w.insert(w.end(), bp, bp + dataBytes);
    }
    // som seu: Icones_Anims\teia.wav, teia_puxao.wav, teia_tiro.wav (WAV PCM) troca o sintetizado
    const char* names[3] = {"teia.wav", "teia_puxao.wav", "teia_tiro.wav"};
    char dir[MAX_PATH]; GetModuleFileNameA(g_hMod, dir, MAX_PATH);
    std::string base(dir); base = base.substr(0, base.find_last_of("\\/") + 1) + "Icones_Anims\\";
    for (int k = 0; k < 3; ++k) {
        FILE* f = fopen((base + names[k]).c_str(), "rb");
        if (!f) continue;
        std::vector<uint8_t> d; uint8_t buf[4096]; size_t r;
        while ((r = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + r);
        fclose(f);
        if (d.size() > 44 && memcmp(d.data(), "RIFF", 4) == 0) g_thwip[k] = std::move(d);
    }
}
bool g_webSound = true;
bool g_aimArm = true;
void thwip(int k) {
    if (!g_webSound) return;
    if (g_thwip[0].empty()) makeThwips();
    PlaySoundA(reinterpret_cast<LPCSTR>(g_thwip[k].data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void spawnWebBolt(Vector3 from, Vector3 to, double nowSec) {
    thwip(2);
    for (int i = 0; i < kMaxWebBolts; ++i) {
        if (!g_webBolts[i].active) {
            g_webBolts[i] = {true, from, to, nowSec + 0.24};
            return;
        }
    }
    g_webBolts[0] = {true, from, to, nowSec + 0.24};
}

void drawWebStrandsOnNpc(Vector3 pPos, bool pinned, Vector3 wNrm) {
    if (!g_visualWeb) return;
    const Vector3 c = vadd(pPos, vec(0.f, 0.f, 0.15f));
    if (pinned) {
        const Vector3 right = vec(-wNrm.y, wNrm.x, 0.f);
        const Vector3 pTL = vadd(c, vadd(vmul(right, -0.75f), vec(0.f, 0.f,  0.85f)));
        const Vector3 pTR = vadd(c, vadd(vmul(right,  0.75f), vec(0.f, 0.f,  0.85f)));
        const Vector3 pBL = vadd(c, vadd(vmul(right, -0.75f), vec(0.f, 0.f, -0.75f)));
        const Vector3 pBR = vadd(c, vadd(vmul(right,  0.75f), vec(0.f, 0.f, -0.75f)));
        drawWebLine(pTL, pBR, true);
        drawWebLine(pTR, pBL, true);
        drawWebLine(vadd(c, vmul(right, -0.80f)), vadd(c, vmul(right, 0.80f)), false);
    } else {
        drawWebLine(vadd(c, vec(-0.45f, -0.45f,  0.45f)), vadd(c, vec( 0.45f,  0.45f, -0.35f)), false);
        drawWebLine(vadd(c, vec( 0.45f, -0.45f,  0.45f)), vadd(c, vec(-0.45f,  0.45f, -0.35f)), false);
    }
}

void updateWebBoltsAndNpcs(double nowSec) {
    for (int i = 0; i < kMaxWebBolts; ++i) {
        if (!g_webBolts[i].active) continue;
        if (nowSec >= g_webBolts[i].endTime) { g_webBolts[i].active = false; continue; }
        drawWebLine(g_webBolts[i].from, g_webBolts[i].to, true);
    }
    for (int i = 0; i < kMaxWebbedNpc; ++i) {
        WebbedNpc& w = g_webbed[i];
        if (!w.active) continue;
        if (!w.ped.valid() || !ENTITY::DOES_ENTITY_EXIST(w.ped) || ENTITY::IS_ENTITY_DEAD(w.ped) || nowSec >= w.endTime) {
            if (w.ped.valid() && ENTITY::DOES_ENTITY_EXIST(w.ped)) {
                ENTITY::FREEZE_ENTITY_POSITION(w.ped, FALSE);
            }
            w.active = false;
            continue;
        }
        drawWebStrandsOnNpc(pos(w.ped), w.pinnedToWall, w.wallNormal);
    }
}

Ped findNpcNearAim(Ped self, Vector3 camPos, Vector3 fwd, Entity directEnt) {
    if (directEnt.valid() && directEnt != self && ENTITY::DOES_ENTITY_EXIST(directEnt) &&
        ENTITY::IS_ENTITY_A_PED(directEnt) && !ENTITY::IS_ENTITY_DEAD(directEnt)) {
        return Ped(directEnt);
    }
    const float dists[] = {7.0f, 14.0f, 22.0f, 32.0f};
    for (float d : dists) {
        const Vector3 probe = vadd(camPos, vmul(fwd, d));
        alignas(16) Ped outP{};
        if (PED::GET_CLOSEST_PED(probe, 3.2f, TRUE, TRUE, Any(reinterpret_cast<uintptr_t>(&outP)), FALSE, FALSE, -1, -1)) {
            if (outP.valid() && outP != self && ENTITY::DOES_ENTITY_EXIST(outP) && !ENTITY::IS_ENTITY_DEAD(outP)) {
                return outP;
            }
        }
    }
    return Ped{};
}

void fireWebAtNpc(Ped self, Ped target, Vector3 handPos, Vector3 shotDir, double nowSec) {
    const Vector3 tPos = pos(target);
    spawnWebBolt(handPos, vadd(tPos, vec(0.f, 0.f, 0.25f)), nowSec);

    int slot = -1;
    for (int i = 0; i < kMaxWebbedNpc; ++i) {
        if (g_webbed[i].active && g_webbed[i].ped == target) { slot = i; break; }
    }
    if (slot < 0) {
        for (int i = 0; i < kMaxWebbedNpc; ++i) {
            if (!g_webbed[i].active) { slot = i; break; }
        }
    }
    if (slot < 0) slot = 0;

    WebbedNpc& w = g_webbed[slot];
    if (!w.active || w.ped != target) {
        w = {true, target, 0, false, vec(0.f, 1.f, 0.f), nowSec + 10.0};
    }
    w.hits++;

    TASK::CLEAR_PED_TASKS_IMMEDIATELY(target, TRUE, TRUE);
    const Vector3 pushDir = vnorm(vec(shotDir.x, shotDir.y, 0.f));

    if (w.hits == 1) {
        // 1o tiro de teia: atordoa e empurra o NPC!
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(target, 1, vadd(vmul(pushDir, 7.0f), vec(0.f, 0.f, 1.5f)), FALSE, FALSE, TRUE, FALSE);
        TASK::TASK_COWER(target, 5000, self, 0);
        w.endTime = nowSec + 8.0;
    } else {
        // 2o+ tiro de teia: verifica se tem parede atras para GRUDAR O NPC NA PAREDE, ou enrola no chao!
        Vector3 wHit{}, wNrm{};
        const Vector3 chest = vadd(tPos, vec(0.f, 0.f, 0.4f));
        if (raycast(chest, vadd(chest, vmul(pushDir, 4.2f)), &wHit, &wNrm) && fabsf(vnorm(wNrm).z) < 0.45f) {
            const Vector3 nFlat = vnorm(vec(wNrm.x, wNrm.y, 0.f));
            const Vector3 pinPos = vadd(wHit, vadd(vmul(nFlat, 0.42f), vec(0.f, 0.f, 0.35f)));
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(target, pinPos, FALSE, FALSE, FALSE, 0.f);
            ENTITY::SET_ENTITY_HEADING(target, atan2f(-nFlat.x, nFlat.y) * 57.2957795f);
            ENTITY::FREEZE_ENTITY_POSITION(target, TRUE);
            TASK::TASK_STAND_STILL(target, 25000);
            w.pinnedToWall = true;
            w.wallNormal = nFlat;
            w.endTime = nowSec + 25.0;
        } else {
            ENTITY::FREEZE_ENTITY_POSITION(target, TRUE);
            TASK::TASK_COWER(target, 20000, self, 0);
            w.pinnedToWall = false;
            w.endTime = nowSec + 20.0;
        }
    }
}

// ---- Detector de Parede Vertical Alta (para Auto-Escalar!) ----
bool detectClimbWall(Vector3 pedPos, Vector3 dir, float reach, Vector3* outHit, Vector3* outNrm) {
    Vector3 dFlat = vec(dir.x, dir.y, 0.f);
    if (vlen(dFlat) < 0.05f) return false;
    dFlat = vnorm(dFlat);

    const Vector3 chest = vadd(pedPos, vec(0.f, 0.f, 0.85f));
    Vector3 hit{}, nrm{};
    if (!raycast(chest, vadd(chest, vmul(dFlat, reach)), &hit, &nrm)) return false;
    Vector3 nUnit = vnorm(nrm);
    if (fabsf(nUnit.z) > 0.35f) return false; // ignora rampas e chao!

    // Confirma que a parede continua mais acima (ignora muros baixos, carros e bancos!)
    const Vector3 upper = vadd(pedPos, vec(0.f, 0.f, 2.05f));
    Vector3 nFlat = vnorm(vec(nUnit.x, nUnit.y, 0.f));
    Vector3 hit2{}, nrm2{};
    if (!raycast(upper, vadd(upper, vmul(nFlat, -(reach + 0.45f))), &hit2, &nrm2)) return false;
    if (fabsf(vnorm(nrm2).z) > 0.40f) return false;

    *outHit = hit;
    *outNrm = nFlat;
    return true;
}

void attachToWall(Ped p, Vector3 hit, Vector3 nFlat, bool startMoving) {
    g_wallNormal = nFlat;
    g_mode = MoveMode::Climb;
    g_pos = vadd(hit, vadd(vmul(g_wallNormal, 0.48f), vec(0.f, 0.f, -0.85f)));
    g_vel = vec(0.f, 0.f, 0.f);
    g_wallMoving = startMoving;
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
    PED::SET_PED_GRAVITY(p, FALSE);
    ENTITY::SET_ENTITY_HEADING(p, atan2f(g_wallNormal.x, -g_wallNormal.y) * 57.2957795f);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, g_pos, FALSE, FALSE, FALSE, 0.f);
    ENTITY::SET_ENTITY_VELOCITY(p, vec(0.f, 0.f, 0.f));
    g_animStarted = playScriptedAnim(p, startMoving ? kAnimWallCrawl : kAnimWallIdle, 0.0f);
}

// ---- Busca Inteligente de Predio ao Redor da Mira ----
bool findWebAnchor(Vector3 pedPos, Vector3 fwd, Vector3* outAnchor, bool* outRealHit) {
    const Vector3 cPos = CAM::GET_GAMEPLAY_CAM_COORD();
    Vector3 fFlat = vec(fwd.x, fwd.y, 0.f);
    if (vlen(fFlat) < 0.05f) fFlat = vec(0.f, 1.f, 0.f);
    fFlat = vnorm(fFlat);
    const Vector3 right = vec(fFlat.y, -fFlat.x, 0.f);

    // Pequeno cone ao redor de ONDE voce esta mirando (para nao falhar na quina de um predio)
    const float yaws[]  = { 0.0f, 0.08f, -0.08f, 0.16f, -0.16f };
    const float elevs[] = { 0.0f, 0.14f, 0.28f };

    float bestScore = -1e9f;
    Vector3 bestPt{};
    bool found = false;

    for (float el : elevs) {
        for (float yw : yaws) {
            Vector3 dir = vnorm(vadd(vadd(fwd, vmul(right, yw)), vec(0.f, 0.f, el)));
            Vector3 to = vadd(cPos, vmul(dir, g_webRange * 1.25f));
            Vector3 hit{};
            if (raycast(cPos, to, &hit)) {
                const Vector3 rel = vsub(hit, pedPos);
                const float d = vlen(rel);
                const float dz = hit.z - pedPos.z;
                if (d >= 5.0f && d <= g_webRange * 1.25f && dz >= 1.5f) {
                    const float score = -fabsf(yw) * 40.0f - fabsf(el) * 20.0f + dz * 0.4f - fabsf(d - 35.0f) * 0.2f;
                    if (score > bestScore) {
                        bestScore = score;
                        bestPt = hit;
                        found = true;
                    }
                }
            }
        }
    }

    if (found) {
        *outAnchor = bestPt;
        *outRealHit = true;
        return true;
    }
    if (g_skyWeb) {
        *outAnchor = vadd(pedPos, vadd(vmul(fFlat, 30.0f), vec(0.f, 0.f, 36.0f)));
        *outRealHit = false;
        return true;
    }
    return false;
}

bool stepPedPos(Ped p, Vector3 nextPos, bool checkLanding, bool* outWallHit = nullptr) {
    Vector3 hit{}, nrm{};
    const Vector3 fromC = vadd(g_pos, vec(0.f, 0.f, 0.7f));
    const Vector3 toC   = vadd(nextPos, vec(0.f, 0.f, 0.7f));
    if (vlen(vsub(toC, fromC)) > 0.05f && raycast(fromC, toC, &hit, &nrm)) {
        const Vector3 nUnit = vnorm(nrm);
        const float impactSpd = -vdot(g_vel, nUnit);
        // Only trigger Wall Crash on actual vertical walls (|nrm.z| < 0.45) at high horizontal impact!
        if (outWallHit && fabsf(nUnit.z) < 0.45f && impactSpd > 22.0f) *outWallHit = true;
        nextPos = vadd(hit, vadd(vmul(nUnit, 0.55f), vec(0.f, 0.f, -0.7f)));
        const float vn = vdot(g_vel, nUnit);
        if (vn < 0.f) g_vel = vsub(g_vel, vmul(nUnit, vn));
    }

    float gz = -9999.f;
    if (groundZ(vadd(nextPos, vec(0.f, 0.f, 1.5f)), &gz)) {
        if (nextPos.z <= gz + 0.95f) {
            nextPos.z = gz + 1.0f;
            g_pos = nextPos;
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, g_pos, FALSE, FALSE, FALSE, 0.f);
            if (checkLanding && g_vel.z <= 0.f) return true;
        }
    }

    g_pos = nextPos;
    ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
    PED::SET_PED_GRAVITY(p, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, g_pos, FALSE, FALSE, FALSE, 0.f);
    // Keep entity physics velocity at 0 while scripted-animating in air so CEventInAir/CTaskFall never aborts the clip!
    ENTITY::SET_ENTITY_VELOCITY(p, vec(0.f, 0.f, 0.f));
    return false;
}

// ---- Loop de Fisica + Animacoes 60Hz ----
void KEROSENE_CALL onTick(void*, double dt_seconds) {
    const float dt = clampf(float(dt_seconds), 0.004f, 0.05f);
    g_now += dt;
    const double nowSec = g_now;

    const Ped p = me();
    if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) return;

    // personagem maior (Master Chief): o jogo devolve o tamanho normal, entao reescreve sempre
    if (g_activeSize != 1.0f && p == g_activeIconPed) miranha_pose::setPedSize(p, g_activeSize);

    if (!g_powers) {
        enterGround(p);
        return;
    }

    if (g_api->get_state(g_api->context) & KEROSENE_STATE_MENU_OPEN) return;

    ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
    PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(p, FALSE);

    const Vector3 curPos = pos(p);
    if (g_mode == MoveMode::Ground) g_pos = curPos;
    {   // braco(s) apontando para a teia: direito no balanco, os dois no puxao (como no video)
        static int ombro[2] = {-2, -2};
        const char* nm[2] = {"SKEL_R_UpperArm", "SKEL_L_UpperArm"};
        const float hr = ENTITY::GET_ENTITY_HEADING(p) * 0.01745329252f, ch = cosf(hr), sh = sinf(hr);
        for (int sd = 0; sd < 2; ++sd) {
            bool on = g_aimArm && ((sd == 0 && g_mode == MoveMode::Swing) || g_mode == MoveMode::Zip);
            const Vector3 alvo = g_mode == MoveMode::Zip ? g_zipTarget : g_anchor;
            Vector3 dl = vec(0.f, 0.f, 1.f);
            if (on) {
                if (ombro[sd] == -2) {
                    uint32_t h = 0; for (const char* q = nm[sd]; *q; ++q) { h += uint8_t(tolower(*q)); h += h << 10; h ^= h >> 6; }
                    h += h << 3; h ^= h >> 11; h += h << 15;
                    ombro[sd] = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(p, int(h));
                }
                Vector3 sp = vadd(curPos, vec(0.f, 0.f, 0.55f));
                if (ombro[sd] >= 0) { const Vector3 b = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(p, ombro[sd]); if (fabsf(b.x) + fabsf(b.y) > 1.f) sp = b; }
                const Vector3 w = vnorm(vsub(alvo, sp));
                dl = vec(w.x * ch + w.y * sh, -w.x * sh + w.y * ch, w.z);   // mundo -> espaco do personagem
            }
            miranha_pose::setArmAim(sd, on, dl.x, dl.y, dl.z);
        }
    }

    const PadInput in = readInput();
    static double swingUpSince = -1.0;
    if (in.swingHeld) swingUpSince = -1.0;
    else if (g_prevSwingIn && swingUpSince < 0.0) swingUpSince = nowSec;
    const bool swingJustPressed  = in.swingHeld && !g_prevSwingIn;
    const bool swingReallyUp     = !in.swingHeld && swingUpSince >= 0.0 && (nowSec - swingUpSince) >= 0.09;
    const bool swingJustReleased = swingReallyUp && g_prevSwingIn;
    const bool zipJustPressed    = in.zipHeld && !g_prevZipIn;
    const bool webShotPressed    = in.webShotHeld && !g_prevWebShot;
    const bool jumpKeyPressed    = in.jumpKey && !g_prevJumpKey;
    const bool aJustPressed      = in.aHeld && !g_prevAHeld;

    if (in.aHeld) g_aHoldTime += dt; else g_aHoldTime = 0.0;

    // Super Pulo dispara APENAS 1 VEZ estando no CHAO (funciona no A/X do controle mesmo correndo, ou Quadrado/Espaco/F)!
    bool triggerSuperJump = false;
    if (g_mode == MoveMode::Ground) {
        if (jumpKeyPressed || aJustPressed) triggerSuperJump = true;
    }

    g_prevSwingIn = in.swingHeld || (g_prevSwingIn && !swingReallyUp);
    g_prevZipIn   = in.zipHeld;
    g_prevWebShot = in.webShotHeld;
    g_prevJumpKey = in.jumpKey;
    g_prevAHeld   = in.aHeld;

    const Vector3 fwd = camDir();
    Vector3 fFlat = vec(fwd.x, fwd.y, 0.f);
    if (vlen(fFlat) < 0.05f) fFlat = vec(0.f, 1.f, 0.f);
    fFlat = vnorm(fFlat);
    const Vector3 right = vec(fFlat.y, -fFlat.x, 0.f);

    Vector3 moveDir = fFlat;
    if (fabsf(in.stickX) > 0.15f || fabsf(in.stickY) > 0.15f) {
        moveDir = vnorm(vadd(vmul(fFlat, in.stickY), vmul(right, in.stickX)));
    }

    // Mira de teia em tempo real no centro da tela + detector de NPC na mira!
    const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
    Vector3 aimHit{};
    Entity aimEnt{};
    const bool aimOk = raycast(camPos, vadd(camPos, vmul(fwd, g_webRange * 1.25f)), &aimHit, nullptr, &aimEnt);
    const float aimDist = aimOk ? vlen(vsub(aimHit, curPos)) : 0.f;
    const Ped aimNpc = findNpcNearAim(p, camPos, fwd, aimEnt);
    const bool canWebNpc   = aimNpc.valid();
    const bool canZipAim   = aimOk && aimDist >= 4.0f && aimDist <= g_webRange * 1.25f;
    const bool canSwingAim = aimOk && aimDist >= 5.0f && aimDist <= g_webRange * 1.25f && aimHit.z > curPos.z + 1.5f;
    if (canWebNpc) drawWebReticle(false, false, true);  // so para mirar em pessoa (tiro de teia)
    {   // mostra onde vai grudar ANTES de apertar (e o proximo ponto durante o balanco)
        static double nextScan = 0; static Vector3 prevPt{}; static bool prevOk = false, prevAimed = false;
        if (canSwingAim) { prevPt = aimHit; prevOk = true; prevAimed = true; }
        else if (nowSec >= nextScan) {
            nextScan = nowSec + 0.12;
            bool real = false; Vector3 a{};
            const bool sky = g_skyWeb; g_skyWeb = false;           // so pontos reais (predio/poste), nao o "ceu"
            prevOk = findWebAnchor(curPos, fwd, &a, &real) && real;
            g_skyWeb = sky;
            prevPt = a; prevAimed = false;
        }
        if (prevOk && g_mode != MoveMode::Zip) drawAnchorMarker(prevPt, vlen(vsub(prevPt, curPos)), prevAimed, nowSec);
    }
    updateWebBoltsAndNpcs(nowSec);

    Vector3 handPos = vadd(g_pos, vec(0.f, 0.f, 0.95f));
    {
        static int boneIdx = -2;
        if (boneIdx == -2) {
            uint32_t h = 0; for (const char* q = "SKEL_R_Hand"; *q; ++q) { h += uint8_t(tolower(*q)); h += h << 10; h ^= h >> 6; }
            h += h << 3; h ^= h >> 11; h += h << 15;
            boneIdx = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(p, int(h));
            char bb[96]; snprintf(bb, sizeof bb, "[Icones] osso SKEL_R_Hand = %d", boneIdx); logLine(bb);
        }
        if (boneIdx >= 0) {
            const Vector3 hp = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(p, boneIdx);
            if (fabsf(hp.x) + fabsf(hp.y) > 1.f && vlen(vsub(hp, g_pos)) < 3.f) handPos = hp;
        }
    }

    // ---- 0. ATIRAR TEIA NAS PESSOAS (B / Circulo / G) ----
    if (webShotPressed && nowSec >= g_webShotCd) {
        g_webShotCd = nowSec + 0.22;
        if (aimNpc.valid()) {
            fireWebAtNpc(p, aimNpc, handPos, fwd, nowSec);
        } else {
            const Vector3 boltEnd = aimOk ? aimHit : vadd(camPos, vmul(fwd, 35.0f));
            spawnWebBolt(handPos, boltEnd, nowSec);
        }
    }

    // ---- 1. SUPER PULO HEROICO (100% OLHANDO PARA FRENTE!) ----
    if (triggerSuperJump && nowSec >= g_jumpCd) {
        g_jumpCd = nowSec + 0.55;
        g_pos = vadd(curPos, vec(0.f, 0.f, 0.65f));
        g_vel = vadd(vmul(moveDir, g_jumpPower * 0.58f), vec(0.f, 0.f, g_jumpPower));
        g_mode = MoveMode::AirArc;
        g_airStartTime = nowSec;
        g_animStarted = playScriptedAnim(p, g_jumpAnimIdx, 0.0f);
        if (!g_animStarted) TASK::TASK_JUMP(p, TRUE);
        ENTITY::SET_ENTITY_HEADING(p, atan2f(-moveDir.x, moveDir.y) * 57.2957795f);
        stepPedPos(p, vadd(g_pos, vmul(g_vel, dt)), false);
        return;
    }

    // ---- 2. WEB ZIP (L1+R1 / LB+RB / Q) ----
    if (zipJustPressed && nowSec >= g_zipCd && canZipAim) {
        if (g_mode == MoveMode::Climb) g_wallJumpCd = nowSec + 0.45;
        g_pos = vadd(curPos, vec(0.f, 0.f, 0.5f));
        g_mode = MoveMode::Zip;
        g_zipTarget = vadd(aimHit, vec(0.f, 0.f, 1.4f));
        thwip(1);
        g_zipEndTime = nowSec + clampf(aimDist / 48.0f, 0.20f, 1.8f);
        g_zipCd = nowSec + 0.35;
        g_vel = vmul(vnorm(vsub(g_zipTarget, g_pos)), 52.0f);
        g_animStarted = playScriptedAnim(p, g_swingAnimIdx, 0.0f);
    }

    if (g_mode == MoveMode::Zip) {
        const Vector3 toT = vsub(g_zipTarget, g_pos);
        const float dist = vlen(toT);
        if (dist < 2.5f || nowSec >= g_zipEndTime || swingJustPressed) {
            g_mode = MoveMode::AirArc;
            g_airStartTime = nowSec;
            g_vel = vadd(vmul(fFlat, 13.0f), vec(0.f, 0.f, 11.5f));
            g_animStarted = playScriptedAnim(p, kAnimFrontFlip, 0.0f);
        } else {
            g_vel = vmul(vnorm(toT), 52.0f);
            ENTITY::SET_ENTITY_HEADING(p, atan2f(-toT.x, toT.y) * 57.2957795f);
            stepPedPos(p, vadd(g_pos, vmul(g_vel, dt)), false);
            drawWebLine(handPos, g_zipTarget, true);
            drawWebLine(leftHandPos(p, handPos), g_zipTarget, true);
            return;
        }
    }

    // ---- 3. BALANCO DE TEIA COM MIRA, PUXAO SUAVE E ENCADEAMENTO ENTRE PREDIOS (Segurar R1/RB / E) ----
    if (swingJustPressed) {
        Vector3 anc{};
        bool realHit = false;
        bool achou = false;
        if (canSwingAim) {
            anc = aimHit;
            realHit = true;
            achou = true;
        }
        if (achou || findWebAnchor(curPos, fwd, &anc, &realHit)) {
            const bool fromGround = (g_mode == MoveMode::Ground);
            if (g_mode == MoveMode::Climb) g_wallJumpCd = nowSec + 0.45;
            g_mode = MoveMode::Swing;
            g_swingRealHit = realHit;
            g_anchor = anc;
            g_pos = fromGround ? vadd(curPos, vec(0.f, 0.f, 1.6f)) : curPos;
            const float rawDist = vlen(vsub(g_pos, g_anchor));
            // Encurta levemente a corda no disparo (18% saindo do chao, 12% no ar) para trazer voce mais perto e subir bonito!
            g_ropeLen = clampf(rawDist * (fromGround ? 0.82f : 0.88f), 9.0f, g_webRange);
            const Vector3 toAncDir = vnorm(vsub(g_anchor, g_pos));
            if (fromGround) {
                // Impulso forte saindo do chao para ja subir e sair encadeando nos outros predios!
                g_vel = vadd(vadd(vmul(fFlat, 22.0f), vmul(toAncDir, 9.0f)), vec(0.f, 0.f, 13.5f));
            } else {
                // No ar: garante impulso pra frente + puxadinha suave na direcao da nova ancora!
                const float curFwd = vdot(g_vel, fFlat);
                if (curFwd < 20.0f) g_vel = vadd(g_vel, vmul(fFlat, 20.0f - curFwd));
                g_vel = vadd(g_vel, vmul(toAncDir, 6.5f));
                if (g_vel.z < 2.0f) g_vel.z = 2.0f;
            }
            g_swingStartTime = nowSec;
            g_swingLoopSwitched = false;
            thwip(0);
            g_animStarted = playScriptedAnim(p, (g_swingAnimIdx == kAnimSwingLoop) ? kAnimStartSwing : g_swingAnimIdx, 0.0f);
        }
    }

    if (swingJustReleased && g_mode == MoveMode::Swing) {
        // Soltar no alto do arco joga pra frente e pra cima: mantem o embalo (+10%) e da um impulso que depende da fase
        const float horizSpd = sqrtf(g_vel.x * g_vel.x + g_vel.y * g_vel.y);
        const Vector3 hDir = horizSpd > 1.f ? vnorm(vec(g_vel.x, g_vel.y, 0.f)) : fFlat;
        const float rising = clampf(g_vel.z / 12.f, 0.f, 1.f);  // subindo = soltou na hora certa
        g_vel = vadd(vmul(g_vel, 1.10f), vadd(vmul(hDir, 4.0f + 4.0f * rising), vec(0.f, 0.f, 5.0f + 7.0f * rising)));
        g_mode = MoveMode::AirArc;
        g_airStartTime = nowSec;
        g_animStarted = playScriptedAnim(p, kAnimSwingLand, 0.0f);
    }

    if (g_mode == MoveMode::Swing && g_prevSwingIn) {
        if (!g_animStarted) {
            g_animStarted = playScriptedAnim(p, (g_swingAnimIdx == kAnimSwingLoop) ? kAnimStartSwing : g_swingAnimIdx, 0.0f);
        } else if (g_swingAnimIdx == kAnimSwingLoop && !g_swingLoopSwitched && (nowSec - g_swingStartTime) >= 0.65) {
            g_swingLoopSwitched = true;
            playScriptedAnim(p, kAnimSwingLoop, 0.0f);
        }

        // ---- Pendulo de verdade, em passos pequenos (o tick do plugin nao roda todo quadro) ----
        const float rdt = clampf(float(dt_seconds), 0.004f, 0.10f);
        const int nSub = int(ceilf(rdt / 0.008f));
        const float h = rdt / float(nSub);
        Vector3 nextPos = g_pos;
        for (int si = 0; si < nSub; ++si) {
            const Vector3 rel = vsub(nextPos, g_anchor);
            const float r = vlen(rel);
            const Vector3 rHat = r > 0.01f ? vmul(rel, 1.0f / r) : vec(0.f, 0.f, -1.f);
            // gravidade
            g_vel.z -= 22.0f * h;
            // impulso de "pumping": so quando passa pela parte de baixo do arco, na direcao em que ja esta indo
            const float below = clampf(-rHat.z, 0.f, 1.f);                 // 1 = bem embaixo da ancora
            Vector3 tang = vsub(g_vel, vmul(rHat, vdot(g_vel, rHat)));
            const float tl = vlen(tang);
            if (tl > 0.5f) {
                tang = vmul(tang, 1.0f / tl);
                const float want = clampf(0.35f + in.stickY * 0.65f, 0.f, 1.f);  // analogico pra frente = mais embalo
                g_vel = vadd(g_vel, vmul(tang, g_swingBoost * 0.55f * below * below * want * h));
            }
            // direcao lateral com o analogico (curvas suaves)
            g_vel = vadd(g_vel, vmul(vec(right.x, right.y, 0.f), in.stickX * 7.0f * h));
            // no comeco a teia recolhe um pouco (sobe bonito)
            if ((nowSec - g_swingStartTime) < 0.35 && g_ropeLen > 12.0f) g_ropeLen -= 9.0f * h;
            nextPos = vadd(nextPos, vmul(g_vel, h));
            // corda: nao estica alem do comprimento (inelastica), sem perder a velocidade tangencial
            const Vector3 rel2 = vsub(nextPos, g_anchor);
            const float r2 = vlen(rel2);
            if (r2 > g_ropeLen && r2 > 0.01f) {
                const Vector3 n2 = vmul(rel2, 1.0f / r2);
                nextPos = vadd(g_anchor, vmul(n2, g_ropeLen));
                const float vr = vdot(g_vel, n2);
                if (vr > 0.f) g_vel = vsub(g_vel, vmul(n2, vr));
            }
        }
        // perto do chao: recolhe a teia para nao raspar
        float gz = -9999.f;
        if (groundZ(vadd(nextPos, vec(0.f, 0.f, 2.0f)), &gz) && nextPos.z - gz < 3.5f && g_ropeLen > 8.0f) {
            g_ropeLen -= 14.0f * rdt;
            if (g_vel.z < 3.0f) g_vel.z += 20.0f * rdt;
        }
        g_vel = vmul(g_vel, 1.0f - 0.03f * rdt);  // arrasto leve do ar
        const float spd = vlen(g_vel);
        if (spd > 70.0f) g_vel = vmul(g_vel, 70.0f / spd);

        // Corpo virado para onde esta indo (suave), nao para a camera
        if (sqrtf(g_vel.x * g_vel.x + g_vel.y * g_vel.y) > 2.0f) {
            const float want = atan2f(-g_vel.x, g_vel.y) * 57.2957795f;
            float cur = ENTITY::GET_ENTITY_HEADING(p), d = want - cur;
            while (d > 180.f) d -= 360.f;
            while (d < -180.f) d += 360.f;
            ENTITY::SET_ENTITY_HEADING(p, cur + d * clampf(float(dt_seconds) * 10.f, 0.f, 1.f));
        }

        const Vector3 pastAnc = vsub(nextPos, g_anchor);
        if ((nowSec - g_swingStartTime) > 0.5 && nextPos.z > g_anchor.z - 1.5f && g_vel.z > 0.f) {
            (void)pastAnc;
            g_vel = vadd(g_vel, vec(0.f, 0.f, 4.0f));
            g_mode = MoveMode::AirArc;
            g_airStartTime = nowSec;
            g_animStarted = playScriptedAnim(p, kAnimSwingLand, 0.0f);
        }

        bool wallCrash = false;
        stepPedPos(p, nextPos, false, &wallCrash);
        if (wallCrash && nowSec > g_crashEndTime && (nowSec - g_swingStartTime) > 0.8 &&
            sqrtf(g_vel.x * g_vel.x + g_vel.y * g_vel.y) > 26.0f) {
            // Bateu na parede em alta velocidade -> toca Wall Crash!
            g_crashEndTime = nowSec + 1.2;
            g_mode = MoveMode::AirArc;
            g_airStartTime = nowSec;
            g_vel = vec(0.f, 0.f, -2.0f);
            playScriptedAnim(p, kAnimWallCrash, 0.0f);
            return;
        }
        drawWebLine(handPos, g_anchor, false);
        return;
    }

    // ---- 4. VOO AEREO PARABOLICO (ZERO T-POSE + AUTO-GRUDAR EM PAREDE!) ----
    if (g_mode == MoveMode::AirArc) {
        // Se a animacao atual (Flip / Swing To Land / Wall Crash) terminou no ar, entra na Pose Aerea em loop!
        if (!miranha_pose::isActive() || miranha_pose::isClipFinished()) {
            playScriptedAnim(p, kAnimAirPose, 0.0f);
        }

        g_vel.z -= 24.0f * dt;
        g_vel = vadd(g_vel, vmul(moveDir, 10.0f * dt));
        g_vel = vmul(g_vel, 1.0f - 0.06f * dt);

        // Sempre olhando para a frente (moveDir / camera) — zero giro estranho para tras!
        ENTITY::SET_ENTITY_HEADING(p, atan2f(-moveDir.x, moveDir.y) * 57.2957795f);

        // Auto-grudar na parede ao pular/voar contra um predio!
        if (g_wallClimb && nowSec >= g_wallJumpCd && (nowSec - g_airStartTime) > 0.12) {
            Vector3 probeDir = (sqrtf(g_vel.x * g_vel.x + g_vel.y * g_vel.y) > 1.5f)
                                   ? vec(g_vel.x, g_vel.y, 0.f)
                                   : moveDir;
            Vector3 wHit{}, wNrm{};
            if (detectClimbWall(g_pos, probeDir, 1.25f, &wHit, &wNrm)) {
                attachToWall(p, wHit, wNrm, fabsf(in.stickX) > 0.18f || fabsf(in.stickY) > 0.18f);
                return;
            }
        }

        bool wallCrash = false;
        const bool landed = stepPedPos(p, vadd(g_pos, vmul(g_vel, dt)), (nowSec - g_airStartTime) > 0.20, &wallCrash);
        (void)wallCrash;
        if (landed) enterGround(p);
        return;
    }

    // ---- 5. ESCALAR PAREDES AUTOMATICO (Engatinhar / Correr na Parede / Wall-Jump!) ----
    if (g_wallClimb) {
        // No chao: se correr pra frente (ou segurar R2/Shift) encostado numa parede alta, gruda automaticamente!
        if (g_mode == MoveMode::Ground && nowSec >= g_wallJumpCd &&
            (in.stickY > 0.45f || in.climbHeld)) {
            Vector3 wHit{}, wNrm{};
            if (detectClimbWall(curPos, moveDir, 1.10f, &wHit, &wNrm)) {
                attachToWall(p, wHit, wNrm, true);
                return;
            }
        }

        if (g_mode == MoveMode::Climb) {
            // Wall-Jump com A/X/Quadrado/Espaco!
            if (aJustPressed || jumpKeyPressed) {
                g_wallJumpCd = nowSec + 0.50;
                g_mode = MoveMode::AirArc;
                g_airStartTime = nowSec;
                g_vel = vadd(vmul(g_wallNormal, 14.0f), vec(0.f, 0.f, 18.0f));
                ENTITY::SET_ENTITY_HEADING(p, atan2f(-g_wallNormal.x, g_wallNormal.y) * 57.2957795f);
                playScriptedAnim(p, kAnimFrontFlip, 0.0f);
                return;
            }

            static double wallSwitchAt = 0.0;
            const float stick = fmaxf(fabsf(in.stickX), fabsf(in.stickY));
            const bool moving = g_wallMoving ? stick > 0.12f : stick > 0.30f;
            if ((moving != g_wallMoving && nowSec - wallSwitchAt >= 0.30) || !miranha_pose::isActive()) {
                wallSwitchAt = nowSec;
                g_wallMoving = moving;
                playScriptedAnim(p, moving ? kAnimWallCrawl : kAnimWallIdle, 0.0f);
            }

            // Direcao lateral ao longo da parede (direita do personagem olhando para a parede)
            const Vector3 wallRight = vec(-g_wallNormal.y, g_wallNormal.x, 0.f);
            const float spd = in.climbHeld ? 14.0f : 6.0f; // R2/RT/Shift = Wall-Run rapido!
            Vector3 nextPos = g_pos;
            if (moving) {
                nextPos = vadd(nextPos, vmul(wallRight, in.stickX * spd * dt));
                nextPos.z += in.stickY * spd * dt;
            }

            // Re-verifica a parede na nova posicao para manter grudado e contornar esquinas/curvas
            const Vector3 chest = vadd(nextPos, vec(0.f, 0.f, 0.85f));
            Vector3 wHit{}, wNrm{};
            if (raycast(chest, vadd(chest, vmul(g_wallNormal, -1.65f)), &wHit, &wNrm) &&
                fabsf(vnorm(wNrm).z) < 0.42f) {
                g_wallNormal = vnorm(vec(wNrm.x, wNrm.y, 0.f));
                g_pos = vadd(wHit, vadd(vmul(g_wallNormal, 0.48f), vec(0.f, 0.f, -0.85f)));

                // Se desceu ate o chao, solta suavemente para andar!
                if (in.stickY < -0.25f) {
                    float gz = -9999.f;
                    if (groundZ(vadd(g_pos, vec(0.f, 0.f, 1.5f)), &gz) && g_pos.z <= gz + 1.05f) {
                        g_wallJumpCd = nowSec + 0.45;
                        enterGround(p);
                        return;
                    }
                }

                ENTITY::SET_ENTITY_HAS_GRAVITY(p, FALSE);
                PED::SET_PED_GRAVITY(p, FALSE);
                ENTITY::SET_ENTITY_HEADING(p, atan2f(g_wallNormal.x, -g_wallNormal.y) * 57.2957795f);
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, g_pos, FALSE, FALSE, FALSE, 0.f);
                ENTITY::SET_ENTITY_VELOCITY(p, vec(0.f, 0.f, 0.f));
                return;
            } else {
                // Chegou no topo do predio -> pula automaticamente por cima da borda!
                g_wallJumpCd = nowSec + 0.50;
                g_mode = MoveMode::AirArc;
                g_airStartTime = nowSec;
                if (in.stickY > 0.15f) {
                    g_vel = vadd(vmul(g_wallNormal, -9.5f), vec(0.f, 0.f, 10.0f));
                    playScriptedAnim(p, kAnimFrontFlip, 0.0f);
                } else {
                    g_vel = vec(0.f, 0.f, 1.5f);
                    playScriptedAnim(p, kAnimAirPose, 0.0f);
                }
                return;
            }
        }
    } else if (g_mode == MoveMode::Climb) {
        g_mode = MoveMode::AirArc;
        g_airStartTime = nowSec;
        g_vel = vec(0.f, 0.f, 2.0f);
        playScriptedAnim(p, kAnimAirPose, 0.0f);
    }
}

// ---- Callbacks de Menu ----
void KEROSENE_CALL onVirarIcone(void* user) {
    const int idx = static_cast<int>(reinterpret_cast<intptr_t>(user));
    g_api->post_job(g_api->context, kIcones[idx].nome, jobVirarIcone, user);
}
void KEROSENE_CALL onVoltar(void*) {
    g_api->post_job(g_api->context, "Voltar ao Normal", jobVoltarNormal, nullptr);
}
void KEROSENE_CALL onTogglePowers(void*, int32_t v) {
    g_powers = v != 0;
    const Ped p = me();
    if (p.valid() && ENTITY::DOES_ENTITY_EXIST(p)) {
        if (!g_powers) enterGround(p);
        else requestAllAnimDicts();
        ENTITY::SET_ENTITY_INVINCIBLE(p, g_powers ? TRUE : FALSE);
        PED::SET_PED_CAN_RAGDOLL(p, g_powers ? FALSE : TRUE);
    }
    note(g_powers ? "Poderes LIGADOS! Mira+RB/E=Teia | LB+RB/Q=Zip | A/X/Espaco=Super Pulo | Parede=Auto-Escalar"
                  : "Poderes desligados");
}
void KEROSENE_CALL onSwingAnim(void*, int32_t idx)     { g_swingAnimIdx = idx; }
void KEROSENE_CALL onJumpAnim(void*, int32_t idx)      { g_jumpAnimIdx = idx; }
void KEROSENE_CALL onToggleSkyWeb(void*, int32_t v)    { g_skyWeb = v != 0; }
void KEROSENE_CALL onToggleVisualWeb(void*, int32_t v) { g_visualWeb = v != 0; }
void KEROSENE_CALL onToggleClimb(void*, int32_t v)     { g_wallClimb = v != 0; }
void KEROSENE_CALL onSwingBoost(void*, float v)        { g_swingBoost = v; }
void KEROSENE_CALL onJumpPower(void*, float v)         { g_jumpPower = v; }
void KEROSENE_CALL onWebRange(void*, float v)          { g_webRange = v; }

void KEROSENE_CALL showAtual(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "%s", g_activeIconName);
}
void KEROSENE_CALL showStatus(void*, char* out, uint32_t cap) {
    if (!g_powers) snprintf(out, cap, "Desligado");
    else if (g_mode == MoveMode::Swing) snprintf(out, cap, "BALANCANDO (%s, %.0fm)", g_swingRealHit ? "Predio Real" : "Ceu", g_ropeLen);
    else if (g_mode == MoveMode::Zip) snprintf(out, cap, "WEB ZIP!");
    else if (g_mode == MoveMode::AirArc) snprintf(out, cap, "VOANDO NO AR!");
    else if (g_mode == MoveMode::Climb) snprintf(out, cap, "ESCALANDO PAREDE!");
    else snprintf(out, cap, "RB/E Teia | LB+RB/Q Zip | B/G Teia NPC | A/X Super Pulo");
}
}  // namespace

extern "C" {
BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hMod = hInst;
        DisableThreadLibraryCalls(hInst);
    } else if (reason == DLL_PROCESS_DETACH) {
        miranha_pose::shutdown();
    }
    return TRUE;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = KEROSENE_ADDON_ABI_MINOR;
    snprintf(out->id, sizeof out->id, "meumod.icones");
    snprintf(out->name, sizeof out->name, "Icones");
    snprintf(out->version, sizeof out->version, "6.2");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->abi_major != KEROSENE_ADDON_ABI_MAJOR) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    miranha_pose::init(g_hMod);
    void* c = api->context;

    const KeroMenu mainPage = api->menu_create(c, "Icones");
    const KeroMenu webPage  = api->menu_create(c, "Poderes Do Homem-Aranha");

    api->add_info(c, mainPage, "Personagem Atual", "Mostra qual icone voce esta usando agora.", showAtual, nullptr);
    api->add_action(c, mainPage, ">> Homem-Aranha (Sam Raimi 2004) <<",
                    "Vira o Homem-Aranha 2004 3D com animacoes reais de balanco e mortal no ar!",
                    onVirarIcone, reinterpret_cast<void*>(intptr_t(0)));
    api->add_action(c, mainPage, ">> Davy Jones <<",
                    "Vira o Davy Jones 3D (com camiseta Flow Games, calca e tenis).",
                    onVirarIcone, reinterpret_cast<void*>(intptr_t(1)));
    api->add_action(c, mainPage, ">> Ghost <<",
                    "Vira o Ghost (Call of Duty): caveira, capuz e poncho.",
                    onVirarIcone, reinterpret_cast<void*>(intptr_t(2)));
    api->add_action(c, mainPage, ">> Master Chief <<",
                    "Vira o Master Chief (Halo), 15% mais alto que as outras pessoas.",
                    onVirarIcone, reinterpret_cast<void*>(intptr_t(3)));
    api->add_action(c, mainPage, "Voltar Ao Normal (Jason / Lucia)",
                    "Volta para o personagem original e desliga os poderes.", onVoltar, nullptr);

    api->add_link(c, mainPage, "Poderes De Teia & Animacoes",
                  "Escolhe a animacao de balanco/pulo (.zcd customizado, paraquedas, mortal de frente/costas) e ajusta a fisica.", webPage);

    g_powersItem = api->add_toggle(c, webPage, "Poderes De Teia (Ativo)",
                    "Mira+RB/E = Teia | LB+RB ou Q = Puxao De Teia | A/X/Quadrado/Espaco = Super Pulo | Parede = Auto-Escalar.",
                    0, onTogglePowers, nullptr);
    api->add_info(c, webPage, "Situacao / Controles", "Estado atual da fisica de teia.", showStatus, nullptr);
    api->add_list(c, webPage, "Animacao Do Balanco",
                  "Swinging Loop usa o combo completo Mixamo (Start Swinging -> Swinging Loop -> Swing To Land -> Pose Aerea)!",
                  kAnimLabels, kMenuAnimCount, g_swingAnimIdx, onSwingAnim, nullptr);
    api->add_list(c, webPage, "Animacao Do Super Pulo",
                  "Animacao disparada no Super Pulo (padrao: Mortal De Frente -> Pose Aerea!).",
                  kAnimLabels, kMenuAnimCount, g_jumpAnimIdx, onJumpAnim, nullptr);
    api->add_toggle(c, webPage, "Braco Mira A Teia", "No balanco o braco direito aponta pro ponto da teia; no puxao, os dois.", 1, [](void*, int32_t v) { g_aimArm = v != 0; }, nullptr);
    api->add_toggle(c, webPage, "Som Da Teia", "O thwip quando a teia sai (balanco, puxao e tiro).", 1, [](void*, int32_t v) { g_webSound = v != 0; }, nullptr);
    api->add_toggle(c, webPage, "Teia Visual 3D",
                    "Mostra o feixe luminoso branco da teia da mao ate o predio.", 1, onToggleVisualWeb, nullptr);
    api->add_toggle(c, webPage, "Teia No Ceu (Se Sem Predio)",
                    "Desligado por padrao: a teia so gruda onde voce mirar! Ligue se quiser balancar em areas abertas.", 0, onToggleSkyWeb, nullptr);
    api->add_toggle(c, webPage, "Auto-Escalar Paredes",
                    "Gruda automaticamente em paredes altas ao correr ou pular contra elas (R2/RT/Shift corre na parede, A/X pula).", 1, onToggleClimb, nullptr);
    api->add_float(c, webPage, "Forca Do Balanco", "Aceleracao durante o balanco de teia.",
                   g_swingBoost, 10.0f, 50.0f, 2.0f, "%.0f", onSwingBoost, nullptr);
    api->add_float(c, webPage, "Forca Do Super Pulo", "Altura/forca do Super Pulo.",
                   g_jumpPower, 12.0f, 45.0f, 2.0f, "%.0f", onJumpPower, nullptr);
    api->add_float(c, webPage, "Alcance Da Teia (m)", "Distancia maxima para grudar teia nos predios.",
                   g_webRange, 30.0f, 160.0f, 10.0f, "%.0f m", onWebRange, nullptr);

    api->register_tick(c, onTick, nullptr);
    return KEROSENE_OK;
}
}
