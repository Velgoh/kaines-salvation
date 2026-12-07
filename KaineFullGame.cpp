#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <string>
#include <unordered_set>
#include <mutex>

// ============================================================================
// NieR Replicant ver.1.22474487139 (Steam v1.0.3.0) - Full-Game Kaine Mod (.asi)
// ============================================================================

namespace {

// RVAs for Steam v1.0.3.0
constexpr uintptr_t RVA_MODEL_SLOTS       = 0x0B892A0; // 5 slots x 0x10 bytes
constexpr uintptr_t RVA_DIFFICULTY        = 0x11FDFA8; // int32_t: 0=Easy, 1=Normal, 2=Hard (verified at 0x65F90C)
constexpr uintptr_t RVA_PLAYER_PTR        = 0x26F9560; // PlayerActor*
constexpr uintptr_t RVA_SAVE_DATA         = 0x4374A20; // SaveData base
constexpr uintptr_t RVA_STAGE_NAME        = 0x4374A24; // saveData + 0x04 (current stage name, e.g. A_*, B_*, E_*, X_*)
constexpr uintptr_t RVA_STORY_PHASE       = 0x4374A48; // saveData + 0x28 (model slot index: 4 = genuine Route E)
constexpr uintptr_t RVA_PART2_FLAGS       = 0x4374F90; // saveData + 0x570 (bit 0x16 = Part 2 / Act II, exact bit at 0x4209D7)
constexpr uintptr_t RVA_SET_TRANSFORM     = 0x06CFE10; // void(Player*, float* mat4x4, uint8_t flag)
constexpr uintptr_t RVA_FIND_CLIP_INDEX   = 0x0674ED0; // int32_t(MotionBank*, const char* clipName)
constexpr uintptr_t RVA_DOOR_PRE_COL      = 0x0585F58; // 6 bytes stolen -> jmp stub
constexpr uintptr_t RVA_DOOR_PRE_COL_CONT = 0x0585F5E; // resume normal collision enable
constexpr uintptr_t RVA_DOOR_PRE_COL_SKIP = 0x0585F6E; // skip premature collision enable
constexpr uintptr_t RVA_DOOR_UPDATE       = 0x0585F6E; // 10 bytes stolen -> smooth normal door walk-through
constexpr uintptr_t RVA_DOOR_UPDATE_CONT  = 0x0585F78; // jmp 0x585FAB (stay in door open state)
constexpr uintptr_t RVA_DOOR_EXIT         = 0x0585F7A; // 7 bytes stolen -> jmp stub
constexpr uintptr_t RVA_DOOR_EXIT_CONT    = 0x0585F81; // resume door exit
constexpr uintptr_t RVA_SCRIPT_WALK_SCALE = 0x0590016; // 22 bytes (2x mov [r14+16234/38], 1.0f)
constexpr uintptr_t RVA_SCRIPT_WALK_CONT  = 0x059002C; // jmp 0x590065
constexpr uintptr_t RVA_LADDER_ON_EXIT    = 0x0595600; // 18 bytes stolen -> detour
constexpr uintptr_t RVA_BOMB_LIFT_ATTACH  = 0x0597668; // 7 bytes stolen -> unlock Kaine once bomb attaches (frame 36)
constexpr uintptr_t RVA_BOMB_LIFT_CONT    = 0x059766F; // stay in bomb lift wait
constexpr uintptr_t RVA_BOMB_LIFT_CARRY   = 0x0597303; // unlock movement & enter bomb carry state
constexpr uintptr_t RVA_BOMB_THROW_REL    = 0x059750E; // 7 bytes stolen -> release Kaine once bomb throws/puts
constexpr uintptr_t RVA_BOMB_THROW_CONT   = 0x0597515; // stay in bomb throw wait
constexpr uintptr_t RVA_BOMB_THROW_EXIT   = 0x059729D; // exit StateActionPickObject cleanly
constexpr uintptr_t RVA_BOMB_EXPLODE_DMG  = 0x0161C99; // 8 bytes stolen (mov dword ptr [rsp+0x30], 0x1f4)
constexpr uintptr_t RVA_BOMB_EXPLODE_CONT = 0x0161CA1; // resume CActorBomb::Explode
constexpr uintptr_t RVA_ENEMY_STATUS_INIT = 0x02A6600; // 16 bytes stolen -> detour (EnemyStatus::Init)

struct Config {
    bool  enabled              = true;
    char  model[16]            = "kaineE";
    bool  logMissingAnims      = true;
    bool  logInteractions      = true;
    bool  syncSaveLevelDisplay = true;
    bool  smoothNormalDoors    = true;
    float normalDoorDuration   = 0.45f;
    float normalDoorDist       = 1.8f;
    float heavyDoorDist        = 3.0f;
    float walkRootMotionScale  = 2.0f;
    bool  ladderTopSafetyNet   = true;
    bool  enemyScalingEnabled  = true;
    float act1HpMult           = 3.5f;
    float act2EasyNormalHpMult = 3.5f;
    float act2HardHpMult       = 1.0f;
    float routeEHpMult         = 1.0f;
    float flatHpMult           = 0.0f;
    bool  logEnemyScaling      = true;
};

Config g_cfg{};
uintptr_t g_base = 0;
uint8_t*  g_codePage = nullptr;
size_t    g_codeCursor = 0;
HMODULE   g_selfMod = nullptr;

std::mutex g_logMutex;
FILE*      g_logFile = nullptr;
std::unordered_set<std::string> g_loggedMissing;
std::atomic<int>     g_enemyLogCount{0};
std::atomic<bool>    g_exiting{false};
std::atomic<int32_t> g_scaledBombDamage{500};
std::atomic<bool>    g_doorUpdateHooked{false};
void*                g_smoothDoorState   = nullptr;
float                g_smoothDoorElapsed = 0.0f;

using FnSetTransform    = void(__fastcall*)(void* player, void* mat4x4, uint8_t flag);
using FnFindClipIndex   = int32_t(__fastcall*)(void* motionBank, const char* clipName);
using FnLadderOnExit    = void(__fastcall*)(void* ladderState, void* stateCtx);
using FnEnemyStatusInit = void(__fastcall*)(void* self, const void* spec, const void* extra, uint8_t resetCurrent);
using FnEnemyGetMaxHp   = int32_t(__fastcall*)(void* self);

FnSetTransform    g_SetTransform      = nullptr;
FnFindClipIndex   g_OrigFindClip      = nullptr;
FnLadderOnExit    g_OrigLadderExit    = nullptr;
FnEnemyStatusInit g_OrigEnemyInit     = nullptr;

// ============================================================================
// Logging
// ============================================================================
void LogFmt(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_logFile) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(g_logFile, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(g_logFile, fmt, ap);
    va_end(ap);
    std::fprintf(g_logFile, "\n");
    std::fflush(g_logFile);
}

void CloseLog() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile) {
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
}

float ParseClampedFloat(const char* s, float defVal, float minVal, float maxVal) {
    if (!s || !s[0]) return defVal;
    char* end = nullptr;
    double v = std::strtod(s, &end);
    if (end == s || !std::isfinite(v)) return defVal;
    return std::clamp(static_cast<float>(v), minVal, maxVal);
}

std::string GetModuleDir(HMODULE mod) {
    char path[MAX_PATH]{};
    GetModuleFileNameA(mod, path, MAX_PATH);
    char* slash = std::strrchr(path, '\\');
    if (slash) *(slash + 1) = '\0';
    return std::string(path);
}

void LoadConfig(const std::string& dir) {
    std::string iniPath = dir + "KaineFullGame.ini";
    char buf[64]{};

    auto readBool = [&](const char* sec, const char* key, bool defVal) -> bool {
        GetPrivateProfileStringA(sec, key, defVal ? "true" : "false", buf, sizeof(buf), iniPath.c_str());
        return (_stricmp(buf, "true") == 0 || std::strcmp(buf, "1") == 0);
    };
    auto readFloat = [&](const char* sec, const char* key, float defVal, float minVal, float maxVal) -> float {
        char defStr[32];
        std::snprintf(defStr, sizeof(defStr), "%.3f", defVal);
        GetPrivateProfileStringA(sec, key, defStr, buf, sizeof(buf), iniPath.c_str());
        return ParseClampedFloat(buf, defVal, minVal, maxVal);
    };

    g_cfg.enabled              = readBool("General", "Enabled", true);
    g_cfg.logMissingAnims      = readBool("General", "LogMissingAnimations", true);
    g_cfg.logInteractions      = readBool("General", "LogInteractions", true);
    g_cfg.syncSaveLevelDisplay = readBool("General", "SyncSaveLevelDisplay", true);
    GetPrivateProfileStringA("General", "Model", "kaineE", g_cfg.model, sizeof(g_cfg.model), iniPath.c_str());
    if (g_cfg.model[0] == '\0') {
        std::strncpy(g_cfg.model, "kaineE", sizeof(g_cfg.model) - 1);
    }
    g_cfg.smoothNormalDoors    = readBool("DoorFix", "SmoothNormalDoors", true);
    g_cfg.normalDoorDuration   = readFloat("DoorFix", "NormalDoorDuration", 0.45f, 0.05f, 5.0f);
    g_cfg.normalDoorDist       = readFloat("DoorFix", "NormalDoorDistance", 1.8f, 0.5f, 10.0f);
    g_cfg.heavyDoorDist        = readFloat("DoorFix", "HeavyDoorDistance", 3.0f, 0.5f, 10.0f);
    g_cfg.walkRootMotionScale  = readFloat("StairsFix", "WalkRootMotionScale", 2.0f, 0.5f, 5.0f);
    g_cfg.ladderTopSafetyNet   = readBool("LadderFix", "TopLedgeSafetyNet", true);
    g_cfg.enemyScalingEnabled  = readBool("EnemyScaling", "Enabled", true);
    g_cfg.act1HpMult           = readFloat("EnemyScaling", "Act1HpMultiplier", 3.5f, 0.0f, 100.0f);
    g_cfg.act2EasyNormalHpMult = readFloat("EnemyScaling", "Act2EasyNormalHpMultiplier", 3.5f, 0.0f, 100.0f);
    g_cfg.act2HardHpMult       = readFloat("EnemyScaling", "Act2HardHpMultiplier", 1.0f, 0.0f, 100.0f);
    g_cfg.routeEHpMult         = readFloat("EnemyScaling", "RouteEHpMultiplier", 1.0f, 0.0f, 100.0f);
    g_cfg.flatHpMult           = readFloat("EnemyScaling", "FlatHpMultiplier", 0.0f, 0.0f, 100.0f);
    g_cfg.logEnemyScaling      = readBool("EnemyScaling", "LogEnemyScaling", true);
}

// ============================================================================
// Game State Helpers
// ============================================================================
void* GetPlayerActor() {
    if (!g_base) return nullptr;
    return *reinterpret_cast<void**>(g_base + RVA_PLAYER_PTR);
}

bool IsKaineE(void* player) {
    if (!player) return false;
    auto* charDef = *reinterpret_cast<uint8_t**>(reinterpret_cast<uintptr_t>(player) + 0x63FF0);
    if (!charDef) return false;
    return charDef[0x28] == 4; // 4 = Route E Kaine (kaineE)
}

std::string ToLowerAscii(const char* s) {
    std::string out;
    if (!s) return out;
    for (; *s; ++s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    }
    return out;
}

bool ContainsICase(const std::string& hayLower, const char* needleLower) {
    return hayLower.find(needleLower) != std::string::npos;
}

// ============================================================================
// Memory & Hook Helpers (zero external dependencies)
// ============================================================================
uint8_t* AllocCodePageNear(uintptr_t target) {
    constexpr size_t PAGE_SZ = 0x10000;
    const uintptr_t minAddr = (target > 0x60000000ULL) ? (target - 0x60000000ULL) : 0x10000ULL;
    const uintptr_t maxAddr = target + 0x60000000ULL;

    // Scan upward from target + 16MB first, then downward
    uintptr_t a = (target + 0x1000000ULL) & ~0xFFFFULL;
    while (a < maxAddr) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi))) break;
        uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.State == MEM_FREE && regionEnd >= a + PAGE_SZ) {
            void* p = VirtualAlloc(reinterpret_cast<void*>(a), PAGE_SZ, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (p) return reinterpret_cast<uint8_t*>(p);
        }
        uintptr_t next = (regionEnd + 0xFFFFULL) & ~0xFFFFULL;
        if (next <= a) break;
        a = next;
    }
    a = (target > 0x1000000ULL) ? ((target - 0x1000000ULL) & ~0xFFFFULL) : minAddr;
    while (a >= minAddr) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi))) break;
        uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.State == MEM_FREE && regionEnd >= a + PAGE_SZ) {
            void* p = VirtualAlloc(reinterpret_cast<void*>(a), PAGE_SZ, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (p) return reinterpret_cast<uint8_t*>(p);
        }
        if (a < minAddr + PAGE_SZ) break;
        a -= PAGE_SZ;
    }
    return nullptr;
}

uint8_t* AllocStub(size_t sz) {
    size_t aligned = (g_codeCursor + 15) & ~size_t(15);
    if (!g_codePage || aligned + sz > 0x10000) return nullptr;
    uint8_t* p = g_codePage + aligned;
    g_codeCursor = aligned + sz;
    return p;
}

bool WriteMem(uintptr_t addr, const void* data, size_t sz) {
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), sz, PAGE_EXECUTE_READWRITE, &oldProt))
        return false;
    std::memcpy(reinterpret_cast<void*>(addr), data, sz);
    VirtualProtect(reinterpret_cast<void*>(addr), sz, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), sz);
    return true;
}

bool PatchRel32Jmp(uintptr_t targetRva, size_t stolenLen, const uint8_t* dst) {
    if (stolenLen < 5 || stolenLen > 32) return false;
    uintptr_t target = g_base + targetRva;
    int64_t rel = static_cast<int64_t>(reinterpret_cast<uintptr_t>(dst)) - static_cast<int64_t>(target + 5);
    if (rel < INT32_MIN || rel > INT32_MAX) return false;

    uint8_t patch[32]{};
    std::memset(patch, 0x90, stolenLen);
    int32_t r32 = static_cast<int32_t>(rel);
    patch[0] = 0xE9;
    std::memcpy(patch + 1, &r32, 4);
    return WriteMem(target, patch, stolenLen);
}

void EmitAbsJmp(uint8_t* at, uintptr_t dst) {
    // FF 25 00 00 00 00 <u64>
    at[0] = 0xFF; at[1] = 0x25;
    uint32_t zero = 0;
    std::memcpy(at + 2, &zero, 4);
    std::memcpy(at + 6, &dst, 8);
}

// Install standard function detour (non-RIP-relative stolen bytes)
template <typename Fn>
bool InstallFunctionDetour(uintptr_t targetRva, size_t stolenLen, void* hookFn, Fn* outTrampoline) {
    uintptr_t target = g_base + targetRva;
    uint8_t* tramp = AllocStub(stolenLen + 14);
    uint8_t* relay = AllocStub(14);
    if (!tramp || !relay) return false;

    std::memcpy(tramp, reinterpret_cast<void*>(target), stolenLen);
    EmitAbsJmp(tramp + stolenLen, target + stolenLen);
    EmitAbsJmp(relay, reinterpret_cast<uintptr_t>(hookFn));

    *outTrampoline = reinterpret_cast<Fn>(tramp);
    return PatchRel32Jmp(targetRva, stolenLen, relay);
}

// ============================================================================
// Hook 1: MotionBank::FindClipIndex (0x674ED0) - Universal Missing-Anim Fallback
// ============================================================================
// Returns explicit override clip name for known interactions (checked BEFORE AnimationPack/sws),
// or nullptr to fall through to prefix probing + generic category fallback.
const char* PickExplicitFallback(const std::string& lower) {
    // 1. Scripted stairs / cutscene walks & idles (MUST map to root-motion clips, NOT in-place AnimationPack!)
    if (ContainsICase(lower, "01_walk") || ContainsICase(lower, "walk^lo") || ContainsICase(lower, "walk-lo")) return "_walk_lp";
    if (ContainsICase(lower, "01_run")  || ContainsICase(lower, "run^lo")  || ContainsICase(lower, "run-lo"))  return "_run_lp";
    if (ContainsICase(lower, "01_dash") || ContainsICase(lower, "dash^lo") || ContainsICase(lower, "dash-lo")) return "_dash_lp_f";
    if (ContainsICase(lower, "01_stay") || ContainsICase(lower, "stay^lo") || ContainsICase(lower, "stay-lo")) return "_idle_lp";

    // 2. Indoor / 2D / narrow-camera jog & room/event jumps (Aerie, Nier's House, Library, etc.)
    if (ContainsICase(lower, "jog_st"))     return "_run_st";
    if (ContainsICase(lower, "jog_ed"))     return "_run_ed";
    if (ContainsICase(lower, "jog"))        return "_run_lp";
    if (ContainsICase(lower, "roomjump"))   return "_runJump";
    if (ContainsICase(lower, "eventjump"))  return "_eventJump";
    if (ContainsICase(lower, "eventland"))  return "_eventLand";

    // 3. NPC dialogue, item pickup / gather, and unsteady cutscene walks (real KAINE015 clips!)
    if (ContainsICase(lower, "talk")) {
        if (ContainsICase(lower, "_lp") || ContainsICase(lower, "idle") || ContainsICase(lower, "loop")) {
            return "_talk_idle_lp";
        }
        return "_talk_f";
    }
    if (ContainsICase(lower, "_item") || ContainsICase(lower, "pick") ||
        ContainsICase(lower, "gather") || ContainsICase(lower, "harvest") ||
        ContainsICase(lower, "_meat")) {
        return "_wait_st";
    }
    if (ContainsICase(lower, "syagami")) {
        if (ContainsICase(lower, "_lo") || ContainsICase(lower, "_lp")) return "_wait_lp";
        if (ContainsICase(lower, "_ed") || (lower.size() >= 2 && lower.compare(lower.size() - 2, 2, "_e") == 0)) return "_wait_ed";
        return "_wait_st";
    }
    if (ContainsICase(lower, "unstead") || ContainsICase(lower, "limp")) {
        if (ContainsICase(lower, "_st")) return "_unsteadily_walk_st";
        if (ContainsICase(lower, "_ed")) return "_unsteadily_walk_ed";
        return "_unsteadily_walk_lp";
    }

    // 4. Fishing (_fish_st, _fish_lp, _fish_ed, _fishHit_f/l/r, _fishGet, _fishLost, NIER030_01_FISHING^L_01)
    if (ContainsICase(lower, "fishing"))     return "_sws_idle_lp";
    if (ContainsICase(lower, "_fish_st"))    return "_sws_idle_st";
    if (ContainsICase(lower, "_fish_lp"))    return "_sws_idle_lp";
    if (ContainsICase(lower, "_fish_ed"))    return "_sws_idle_ed";
    if (ContainsICase(lower, "_fishhit_f"))  return "_sws_guardWalk_lp_f";
    if (ContainsICase(lower, "_fishhit_l"))  return "_sws_guardWalk_lp_l";
    if (ContainsICase(lower, "_fishhit_r"))  return "_sws_guardWalk_lp_r";
    if (ContainsICase(lower, "_fishget"))    return "_landToRun";
    if (ContainsICase(lower, "_fishlost"))   return "_walk_ed";

    // 4. Boar riding (MUST be distinct valid clips so StateActionRideBoar cmp ebx, eax never collides!)
    if (ContainsICase(lower, "_boarride_l")) return "_dashJump_st";
    if (ContainsICase(lower, "_boarride_r")) return "_runJump_st";
    if (ContainsICase(lower, "_boaridle"))   return "_eventIdle_lp";
    if (ContainsICase(lower, "_boarwalk"))   return "_walk_lp";
    if (ContainsICase(lower, "_boardash"))   return "_dash_lp_f";
    if (ContainsICase(lower, "_boarout_l"))  return "_dashJumpLand";
    if (ContainsICase(lower, "_boarout_r"))  return "_sws_guardRunLand";

    // 5. Pushable boxes (StateActionBoxMove snaps box+player programmatically once clip ends!)
    if (ContainsICase(lower, "box_stay_begin") || ContainsICase(lower, "boxstay_st")) return "_sws_idle_st";
    if (ContainsICase(lower, "box_stay_end")   || ContainsICase(lower, "boxstay_ed")) return "_sws_idle_ed";
    if (ContainsICase(lower, "box_stay")       || ContainsICase(lower, "boxstay"))    return "_sws_idle_lp";
    if (ContainsICase(lower, "box_") && ContainsICase(lower, "push"))                 return "_sws_walk_st";
    if (ContainsICase(lower, "box_") && ContainsICase(lower, "pull"))                 return "_sws_walk_ed";

    return nullptr;
}

const char* PickGenericFallback(const std::string& lower) {
    if (ContainsICase(lower, "push")) return "_sws_walk_st";
    if (ContainsICase(lower, "pull")) return "_sws_walk_ed";

    // Movement / jump / drop / land / turn / damage specific fallbacks
    if (ContainsICase(lower, "jump2nd")) {
        return ContainsICase(lower, "dash") ? "_dashJump2nd" : "_runJump2nd";
    }
    if (ContainsICase(lower, "jump_st")) {
        return ContainsICase(lower, "dash") ? "_dashJump_st" : "_runJump_st";
    }
    if (ContainsICase(lower, "jump")) {
        return ContainsICase(lower, "dash") ? "_dashJump" : "_runJump";
    }
    if (ContainsICase(lower, "drop")) {
        return ContainsICase(lower, "guard") ? "_sws_guardRunDrop_lp" : "_dashJumpDrop_lp";
    }
    if (ContainsICase(lower, "land")) {
        return ContainsICase(lower, "guard") ? "_sws_guardRunLand" : "_dashJumpLand";
    }
    if (ContainsICase(lower, "turn")) {
        // Only sprint-dash turns use _dashTurn; standing NPC/dialogue turns (turn90R/L) stay calm in place!
        return ContainsICase(lower, "dash") ? "_dashTurn" : "_wait_st";
    }
    if (ContainsICase(lower, "dmg")) {
        return "_dmgBlowPassive_st_f";
    }

    // Looping vs one-shot classification so no state machine ever hangs on a looping clip!
    bool isLoop = ContainsICase(lower, "_lp") || ContainsICase(lower, "_lo") ||
                  ContainsICase(lower, "loop") || ContainsICase(lower, "^lo") ||
                  ContainsICase(lower, "idle") || ContainsICase(lower, "stay") ||
                  ContainsICase(lower, "wait");
    if (isLoop) {
        if (ContainsICase(lower, "dash")) return "_dash_lp_f";
        if (ContainsICase(lower, "run") || ContainsICase(lower, "jog")) return "_run_lp";
        if (ContainsICase(lower, "walk")) return "_walk_lp";
        return "_idle_lp";
    }
    if (ContainsICase(lower, "run_st") || ContainsICase(lower, "jog_st")) return "_run_st";
    if (ContainsICase(lower, "run_ed") || ContainsICase(lower, "jog_ed")) return "_run_ed";
    if (ContainsICase(lower, "walk_st")) return "_walk_st";
    return "_walk_ed";
}

int32_t __fastcall Hook_FindClipIndex(void* motionBank, const char* clipName) {
    int32_t idx = g_OrigFindClip(motionBank, clipName);
    if (idx >= 0 || !clipName || !clipName[0]) {
        return idx;
    }

    void* player = GetPlayerActor();
    if (!player || !IsKaineE(player)) {
        return idx;
    }

    // Only intercept the player's MotionBank (player + 0x163C0)
    if (motionBank != reinterpret_cast<uint8_t*>(player) + 0x163C0) {
        return idx;
    }

    // Strip prefix up to first '_' (same as engine)
    const char* suffix = std::strchr(clipName, '_');
    const char* norm = suffix ? suffix : clipName;
    std::string lower = ToLowerAscii(norm);

    // Doors:
    // - Heavy stone doors (_doorPull / _doorPush) MUST return -1 so vanilla timing & PlayerCloseDoor stay 100% intact.
    // - Normal doors (_doorPull_l / _doorPull_r) play _run_lp while OnDoorUpdate smoothly walks Kaine through!
    if (lower == "_doorpull" || lower == "_doorpush") {
        return idx;
    }
    if (lower == "_doorpull_l" || lower == "_doorpull_r") {
        if (!g_cfg.smoothNormalDoors || !g_doorUpdateHooked.load(std::memory_order_acquire)) {
            return idx;
        }
        int32_t runIdx = g_OrigFindClip(motionBank, "_run_lp");
        if (runIdx < 0) runIdx = g_OrigFindClip(motionBank, "_walk_lp");
        return runIdx;
    }

    int32_t resolved = -1;
    std::string chosenName;

    auto tryName = [&](const std::string& cand) -> bool {
        int32_t r = g_OrigFindClip(motionBank, cand.c_str());
        if (r >= 0) {
            resolved = r;
            chosenName = cand;
            return true;
        }
        return false;
    };

    // Priority 1: Explicit interaction mappings (stairs/fishing/boar/boxes)
    if (const char* expFb = PickExplicitFallback(lower)) {
        tryName(expFb);
    }

    // Priority 2: Weapon-class remap (_swl_ / _spr_ -> _sws_), then _sws / _AnimationPack variants
    if (resolved < 0 && suffix) {
        if (lower.rfind("_swl_", 0) == 0 || lower.rfind("_spr_", 0) == 0) {
            tryName(std::string("_sws_") + (suffix + 5));
        }
        if (resolved < 0 && !tryName(std::string("_sws") + suffix)) {
            tryName(std::string("_AnimationPack") + suffix);
        }
    }

    // Priority 3: Generic looping / one-shot category fallback
    if (resolved < 0) {
        if (!tryName(PickGenericFallback(lower))) {
            if (!tryName("_walk_ed")) {
                tryName("_idle_lp");
            }
        }
    }

    if (g_cfg.logMissingAnims) {
        std::string key = clipName;
        bool shouldLog = false;
        {
            std::lock_guard<std::mutex> lock(g_logMutex);
            if (g_loggedMissing.insert(key).second) {
                shouldLog = true;
            }
        }
        if (shouldLog) {
            LogFmt("[AnimFallback] missing='%s' -> fallback='%s' (idx=%d)",
                   clipName, chosenName.empty() ? "<none>" : chosenName.c_str(), resolved);
        }
    }

    return resolved;
}

// ============================================================================
// Hook 2 & 3: StateActionOpenDoor::OnUpdate (0x585F58 & 0x585F7A)
// ============================================================================
float ComputeDoorFwdProgress(void* doorState, void* player) {
    auto* ds = reinterpret_cast<uint8_t*>(doorState);
    auto* pl = reinterpret_cast<uint8_t*>(player);
    float curX   = *reinterpret_cast<float*>(pl + 0x9C);
    float curZ   = *reinterpret_cast<float*>(pl + 0xBC);
    float startX = *reinterpret_cast<float*>(ds + 0x120);
    float startZ = *reinterpret_cast<float*>(ds + 0x140);
    float fwdX   = *reinterpret_cast<float*>(ds + 0x11C);
    float fwdZ   = *reinterpret_cast<float*>(ds + 0x13C);
    return (curX - startX) * fwdX + (curZ - startZ) * fwdZ;
}

void MovePlayerThroughDoor(void* doorState, void* player) {
    auto* ds = reinterpret_cast<uint8_t*>(doorState);
    auto* pl = reinterpret_cast<uint8_t*>(player);
    int32_t doorType = *reinterpret_cast<int32_t*>(ds + 0xE0);
    float dist = (doorType == 0) ? g_cfg.normalDoorDist : g_cfg.heavyDoorDist;

    for (size_t off = 0; off < 0x30; off += 0x10) {
        float fwd   = *reinterpret_cast<float*>(ds + 0x11C + off);
        float start = *reinterpret_cast<float*>(ds + 0x120 + off);
        *reinterpret_cast<float*>(pl + 0x9C + off) = start + fwd * dist;
    }
    if (g_cfg.logInteractions) {
        LogFmt("[DoorFix] Moved Kaine +%.2fm through %s door (e0=%d, newPos=(%.2f, %.2f, %.2f))",
               dist, (doorType == 0) ? "normal" : "heavy", doorType,
               *reinterpret_cast<float*>(pl + 0x9C),
               *reinterpret_cast<float*>(pl + 0xAC),
               *reinterpret_cast<float*>(pl + 0xBC));
    }
}

// Called from 0x585F58 (heavy stone door mid-anim collision re-enable):
// Returns 1 if handled (skip premature collision re-enable), 0 for normal Nier flow.
extern "C" uint8_t __fastcall OnDoorPreCollision(void* doorState, void* player) {
    if (!doorState || !player || !IsKaineE(player)) {
        return 0;
    }
    float prog = ComputeDoorFwdProgress(doorState, player);
    if (prog >= 0.75f) {
        return 0; // Real animation already walked player through door
    }
    MovePlayerThroughDoor(doorState, player);
    g_SetTransform(player, reinterpret_cast<uint8_t*>(player) + 0x90, 1);
    *reinterpret_cast<uint8_t*>(reinterpret_cast<uint8_t*>(doorState) + 0x146) = 1;
    return 1;
}

// Called every frame from 0x585F6E while StateActionOpenDoor is in Substate 0x288:
// For normal doors (e0 == 0), smoothly glides Kaine forward through the opening doorway
// and returns 1 once she reaches NormalDoorDistance so StateActionOpenDoor exits cleanly.
// Heavy stone doors (e0 != 0) are left 100% untouched (handled safely by OnDoorPreCollision).
extern "C" uint8_t __fastcall OnDoorUpdate(void* doorState, void* player, void* stateCtx) {
    if (!g_cfg.smoothNormalDoors || !doorState || !player || !IsKaineE(player)) {
        return 0;
    }
    auto* ds = reinterpret_cast<uint8_t*>(doorState);
    int32_t doorType = *reinterpret_cast<int32_t*>(ds + 0xE0);
    if (doorType != 0) {
        return 0; // Heavy stone doors keep exact vanilla timing & PlayerCloseDoor contract
    }

    int32_t subState = *reinterpret_cast<int32_t*>(ds + 0xF0);
    if (subState != 0x288 || g_smoothDoorState != doorState) {
        // First frame entering Substate 0x288 (subState is still 0x24C)
        g_smoothDoorState   = doorState;
        g_smoothDoorElapsed = 0.0f;
    } else {
        float dt = stateCtx ? *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(stateCtx) + 0x18) : (1.0f / 60.0f);
        if (!(dt > 0.0f && dt < 0.25f)) {
            dt = 1.0f / 60.0f;
        }
        g_smoothDoorElapsed += dt;
    }

    float dur = (std::max)(g_cfg.normalDoorDuration, 0.05f);
    float t   = std::clamp(g_smoothDoorElapsed / dur, 0.0f, 1.0f);
    float e   = t * t * (3.0f - 2.0f * t); // smoothstep

    auto* pl = reinterpret_cast<uint8_t*>(player);
    float curDist = g_cfg.normalDoorDist * e;
    for (size_t off = 0; off < 0x30; off += 0x10) {
        float fwd   = *reinterpret_cast<float*>(ds + 0x11C + off);
        float start = *reinterpret_cast<float*>(ds + 0x120 + off);
        *reinterpret_cast<float*>(pl + 0x9C + off) = start + fwd * curDist;
    }
    g_SetTransform(player, pl + 0x90, 0);

    if (t >= 1.0f) {
        g_smoothDoorState = nullptr;
        if (g_cfg.logInteractions) {
            LogFmt("[DoorFix] Smoothly walked Kaine +%.2fm through normal door (%.2fs, newPos=(%.2f, %.2f, %.2f))",
                   g_cfg.normalDoorDist, g_smoothDoorElapsed,
                   *reinterpret_cast<float*>(pl + 0x9C),
                   *reinterpret_cast<float*>(pl + 0xAC),
                   *reinterpret_cast<float*>(pl + 0xBC));
        }
        return 1; // Jump cleanly to 0x585F7A (StateActionOpenDoor exit)
    }
    return 0;
}

// Called from 0x585F7A (door state exit):
extern "C" void __fastcall OnDoorExit(void* doorState, void* player) {
    if (g_smoothDoorState == doorState) {
        g_smoothDoorState = nullptr;
    }
    if (!doorState || !player || !IsKaineE(player)) {
        return;
    }
    float prog = ComputeDoorFwdProgress(doorState, player);
    if (prog < 0.75f) {
        MovePlayerThroughDoor(doorState, player);
    }
}

// ============================================================================
// Hook 4: Scripted Walk Root-Motion Scale (0x590016)
// ============================================================================
extern "C" void __fastcall OnScriptWalkScale(void* player, const char* clipName) {
    auto* pl = reinterpret_cast<uint8_t*>(player);
    float scale = 1.0f;
    if (IsKaineE(player) && clipName) {
        std::string lower = ToLowerAscii(clipName);
        if (ContainsICase(lower, "walk")) {
            scale = g_cfg.walkRootMotionScale;
            if (g_cfg.logInteractions) {
                LogFmt("[StairsFix] Scaled scripted walk '%s' root motion to %.2fx", clipName, scale);
            }
        }
    }
    *reinterpret_cast<float*>(pl + 0x16234) = scale;
    *reinterpret_cast<float*>(pl + 0x16238) = scale;
}

// ============================================================================
// Hook 5: StateActionLadder::OnExit (0x595600) - Top-Ledge Safety Net
// ============================================================================
void __fastcall Hook_LadderOnExit(void* ladderState, void* stateCtx) {
    if (g_cfg.ladderTopSafetyNet && ladderState && stateCtx) {
        void* player = GetPlayerActor();
        if (player && IsKaineE(player)) {
            auto* ls = reinterpret_cast<uint8_t*>(ladderState);
            int32_t subState = *reinterpret_cast<int32_t*>(ls + 0x24);
            auto* ladderObj  = *reinterpret_cast<uint8_t**>(ls + 0x18);
            // Substate 4 = ladder_up_end (exiting at the top of a ladder)
            if (subState == 4 && ladderObj) {
                auto* pl = reinterpret_cast<uint8_t*>(player);
                float topX = *reinterpret_cast<float*>(ladderObj + 0x10);
                float topY = *reinterpret_cast<float*>(ladderObj + 0x14);
                float topZ = *reinterpret_cast<float*>(ladderObj + 0x18);
                float curY = *reinterpret_cast<float*>(pl + 0xAC);
                if (curY < topY - 0.15f) {
                    float fwdX = *reinterpret_cast<float*>(pl + 0x98);
                    float fwdZ = *reinterpret_cast<float*>(pl + 0xB8);
                    *reinterpret_cast<float*>(pl + 0x9C) = topX + fwdX * 0.65f;
                    *reinterpret_cast<float*>(pl + 0xAC) = topY + 0.05f;
                    *reinterpret_cast<float*>(pl + 0xBC) = topZ + fwdZ * 0.65f;
                    g_SetTransform(player, pl + 0x90, 1);
                    if (g_cfg.logInteractions) {
                        LogFmt("[LadderFix] Top-ledge assist -> (%.2f, %.2f, %.2f) (was Y=%.2f, topY=%.2f)",
                               topX + fwdX * 0.65f, topY + 0.05f, topZ + fwdZ * 0.65f, curY, topY);
                    }
                }
            }
        }
    }
    g_OrigLadderExit(ladderState, stateCtx);
}

// ============================================================================
// Hook 6 & 7: StateActionPickObject (0x597668 & 0x59750E) - Junk Heap Bomb Fix
// ============================================================================
// NIER025_bombLift / bombThrow / bombPut fall back to _walk_ed (~3.5s long), which
// keeps Kaine frozen for ~3 seconds AFTER the bomb attaches (frame 36) or throws (frame 24).
// Unlocking Kaine on the exact frame the bomb attaches/releases matches vanilla Nier timing!
extern "C" uint8_t __fastcall ShouldFinishBombLift(void* pickState, void* player) {
    if (!pickState || !player || !IsKaineE(player)) return 0;
    auto* ps = reinterpret_cast<uint8_t*>(pickState);
    if (ps[0x50] != 0) return 0; // Wait if initial alignment lerp is still running
    if (g_cfg.logInteractions) {
        LogFmt("[BombFix] Bomb attached -> unlocking Kaine immediately into carry state");
    }
    return 1;
}

extern "C" uint8_t __fastcall ShouldFinishBombThrow(void* player, void* stateCtx) {
    if (!player || !stateCtx || !IsKaineE(player)) return 0;
    // Clear movement lock and stop pick_object_throw/put action cleanly (same as 0x597303..0x597320)
    reinterpret_cast<uint8_t*>(stateCtx)[0x431] = 0;
    auto* actionMgr = reinterpret_cast<uint8_t*>(player) + 0x143E0;
    auto* channel   = reinterpret_cast<uint8_t*>(player) + 0x14FB0;
    auto** vtbl     = *reinterpret_cast<void***>(actionMgr);
    if (vtbl && vtbl[0x20 / sizeof(void*)]) {
        using FnStopAction = void(__fastcall*)(void*, void*);
        reinterpret_cast<FnStopAction>(vtbl[0x20 / sizeof(void*)])(actionMgr, channel);
    }
    if (g_cfg.logInteractions) {
        LogFmt("[BombFix] Bomb thrown/put -> releasing Kaine cleanly");
    }
    return 1;
}

// ============================================================================
// Hook 8: EnemyStatus::Init (0x2A6600) - Adaptive Route E Difficulty Scaling
// ============================================================================
bool IsGenuineRouteEStage(int32_t modelSlot, const char* stageName) {
    if (modelSlot == 4) return true;
    if (stageName && (stageName[0] == 'E' || stageName[0] == 'e') && stageName[1] == '_') {
        return true; // E_CLIFF_VILLAGE_01, E_NORTH_FIELD_01, E_FOREST_FIELD_01..04
    }
    return false;
}

bool IsGenuineRouteE(int32_t modelSlot) {
    const char* stage = g_base ? reinterpret_cast<const char*>(g_base + RVA_STAGE_NAME) : nullptr;
    return IsGenuineRouteEStage(modelSlot, stage);
}

float ComputeEnemyHpMultiplier(int32_t phase, bool isPart2, int32_t diff, const char* stageName) {
    if (g_cfg.flatHpMult > 0.0f) {
        return g_cfg.flatHpMult;
    }
    if (IsGenuineRouteEStage(phase, stageName)) {
        return g_cfg.routeEHpMult; // Genuine Route E (already tuned for Kaine on Easy/Normal/Hard)
    }
    if (isPart2 || phase == 2 || phase == 3) {
        // Part 2 / Act II:
        // - Vanilla Hard (diff == 2) already multiplies HP by 15x (5x higher than Route E Hard's 3x) -> 1.0x
        // - Vanilla Easy/Normal (diff 0/1) stays at 1.0x -> 3.5x matches Route E Easy/Normal!
        return (diff == 2) ? g_cfg.act2HardHpMult : g_cfg.act2EasyNormalHpMult;
    }
    // Part 1 / Act I (and Prologue):
    // Vanilla Easy=1x, Normal=1x, Hard=3x matches Route E's difficulty ratios -> 3.5x adapts to all 3!
    return g_cfg.act1HpMult;
}

int32_t ComputeScaledBombDamage(float mult) {
    return static_cast<int32_t>(std::clamp<int64_t>(std::llround(500.0 * static_cast<double>(mult)), 100, 50000));
}

void UpdateScaledBombDamage(float mult) {
    g_scaledBombDamage.store(ComputeScaledBombDamage(mult), std::memory_order_relaxed);
}

float GetActiveEnemyHpMultiplier(int32_t& outPhase, bool& outIsPart2, int32_t& outDiff) {
    outPhase   = g_base ? *reinterpret_cast<int32_t*>(g_base + RVA_STORY_PHASE) : 0;
    outIsPart2 = g_base ? (((*reinterpret_cast<uint64_t*>(g_base + RVA_PART2_FLAGS) >> 0x16) & 1ULL) != 0) : false;
    outDiff    = g_base ? *reinterpret_cast<int32_t*>(g_base + RVA_DIFFICULTY) : 1; // 0=Easy, 1=Normal, 2=Hard
    const char* stage = g_base ? reinterpret_cast<const char*>(g_base + RVA_STAGE_NAME) : nullptr;
    return ComputeEnemyHpMultiplier(outPhase, outIsPart2, outDiff, stage);
}

void __fastcall Hook_EnemyStatusInit(void* self, const void* spec, const void* extra, uint8_t resetCurrent) {
    if (!g_cfg.enemyScalingEnabled || !self || !spec) {
        g_OrigEnemyInit(self, spec, extra, resetCurrent);
        return;
    }

    auto* st = reinterpret_cast<uint8_t*>(self);
    int32_t oldMaxHp = *reinterpret_cast<int32_t*>(st + 0x10);
    int32_t oldCurHp = *reinterpret_cast<int32_t*>(st + 0x2EC);

    g_OrigEnemyInit(self, spec, extra, resetCurrent);

    // Only scale when playing as Kaine (kaineE)
    void* player = GetPlayerActor();
    if (!player || !IsKaineE(player)) {
        return;
    }

    int32_t baseMaxHp = *reinterpret_cast<int32_t*>(st + 0x10);
    if (baseMaxHp <= 1) {
        return; // Leave 1-HP props / triggers untouched
    }

    int32_t phase = 0;
    bool isPart2 = false;
    int32_t diff = 1;
    float mult = GetActiveEnemyHpMultiplier(phase, isPart2, diff);
    UpdateScaledBombDamage(mult);
    if (mult <= 0.0f || std::fabs(mult - 1.0f) < 0.001f) {
        return;
    }

    int64_t scaled64 = static_cast<int64_t>(std::llround(static_cast<double>(baseMaxHp) * static_cast<double>(mult)));
    int32_t scaledMaxHp = static_cast<int32_t>(std::clamp<int64_t>(scaled64, 1, 50000000));
    *reinterpret_cast<int32_t*>(st + 0x10) = scaledMaxHp;

    if (resetCurrent != 0) {
        // Re-query GetMaxHP (vtable + 0x78) so any status modifiers are respected
        auto** vtbl = *reinterpret_cast<void***>(self);
        int32_t finalMaxHp = scaledMaxHp;
        if (vtbl && vtbl[0x78 / sizeof(void*)]) {
            auto getMaxHp = reinterpret_cast<FnEnemyGetMaxHp>(vtbl[0x78 / sizeof(void*)]);
            finalMaxHp = getMaxHp(self);
        }
        *reinterpret_cast<int32_t*>(st + 0x2EC) = finalMaxHp;
    } else {
        // Mid-fight phase/stat refresh: preserve HP (avoid 0x2A66B8 clamping down to unscaled spec->maxHP)
        if (oldMaxHp > 0 && oldCurHp > 0) {
            int32_t restoredCurHp = (oldMaxHp == scaledMaxHp)
                ? (std::min)(oldCurHp, scaledMaxHp)
                : static_cast<int32_t>(std::clamp<int64_t>(
                      static_cast<int64_t>(std::llround(static_cast<double>(oldCurHp) * static_cast<double>(scaledMaxHp) / static_cast<double>(oldMaxHp))),
                      1, scaledMaxHp));
            *reinterpret_cast<int32_t*>(st + 0x2EC) = restoredCurHp;
        }
    }

    if (g_cfg.logEnemyScaling && resetCurrent != 0) {
        int n = g_enemyLogCount.fetch_add(1);
        if (n < 50) {
            const char* diffName = (diff == 0) ? "Easy" : (diff == 2 ? "Hard" : "Normal");
            LogFmt("[EnemyScaling] diff=%s phase=%d part2=%d mult=%.2fx baseHP=%d -> scaledHP=%d",
                   diffName, phase, isPart2 ? 1 : 0, mult, baseMaxHp, *reinterpret_cast<int32_t*>(st + 0x2EC));
        }
    }
}

// Mirrors Kaine's Route E level/EXP (+0xE3C/+0xE40) to Nier's save-preview slot (+0x64/+0x70)
// during Act I/II so the Save/Load screen displays your real level instead of Lv. 1.
void SyncSaveLevelPreviewOnce() {
    if (!g_base) return;
    void* player = GetPlayerActor();
    if (!player || !IsKaineE(player)) {
        g_scaledBombDamage.store(500, std::memory_order_relaxed);
        return;
    }

    // Keep environmental bomb damage (base 500) in sync with active enemy/boss HP scaling
    if (g_cfg.enemyScalingEnabled) {
        int32_t ph = 0; bool p2 = false; int32_t df = 1;
        UpdateScaledBombDamage(GetActiveEnemyHpMultiplier(ph, p2, df));
    } else {
        g_scaledBombDamage.store(500, std::memory_order_relaxed);
    }

    if (!g_cfg.syncSaveLevelDisplay) return;

    auto* save = reinterpret_cast<uint8_t*>(g_base + RVA_SAVE_DATA);
    const char* stage = reinterpret_cast<const char*>(g_base + RVA_STAGE_NAME);
    if (!stage[0]) return; // Not in-game yet (title screen)

    int32_t routeEFlag = *reinterpret_cast<int32_t*>(save + 0xE30);
    int32_t modelSlot  = *reinterpret_cast<int32_t*>(save + 0x28);
    if (routeEFlag != 1 || IsGenuineRouteE(modelSlot)) return;

    int32_t kLv  = *reinterpret_cast<int32_t*>(save + 0xE3C);
    int32_t kExp = *reinterpret_cast<int32_t*>(save + 0xE40);
    int32_t nLv  = *reinterpret_cast<int32_t*>(save + 0x64);
    int32_t nExp = *reinterpret_cast<int32_t*>(save + 0x70);

    if (kLv > 0 && kLv <= 99 && (kLv > nLv || (kLv == nLv && kExp > nExp))) {
        *reinterpret_cast<int32_t*>(save + 0x64) = kLv;
        *reinterpret_cast<int32_t*>(save + 0x70) = kExp;
    }
}

// ============================================================================
// Mid-Function Assembly Stub Builders
// ============================================================================
bool InstallDoorPreColHook() {
    // 0x585F58: 6 bytes (48 8B 07 49 8B D5)
    // Stub:
    //   sub rsp, 0x20
    //   mov rcx, rdi
    //   mov rdx, rsi
    //   mov rax, &OnDoorPreCollision
    //   call rax
    //   add rsp, 0x20
    //   test al, al
    //   jne skip_label
    //   mov rax, [rdi]
    //   mov rdx, r13
    //   jmp abs RVA_DOOR_PRE_COL_CONT
    // skip_label:
    //   jmp abs RVA_DOOR_PRE_COL_SKIP
    uint8_t* stub = AllocStub(80);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x48, 0x83, 0xEC, 0x20});          // sub rsp, 0x20
    emit({0x48, 0x89, 0xF9});                // mov rcx, rdi
    emit({0x48, 0x89, 0xF2});                // mov rdx, rsi
    emit({0x48, 0xB8});                      // mov rax, imm64
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&OnDoorPreCollision);
    std::memcpy(p, &fnAddr, 8); p += 8;
    emit({0xFF, 0xD0});                      // call rax
    emit({0x48, 0x83, 0xC4, 0x20});          // add rsp, 0x20
    emit({0x84, 0xC0});                      // test al, al
    emit({0x75, 0x14});                      // jne +20 (skip 3+3+14 = 20 bytes)
    emit({0x48, 0x8B, 0x07});                // mov rax, [rdi]
    emit({0x49, 0x8B, 0xD5});                // mov rdx, r13
    EmitAbsJmp(p, g_base + RVA_DOOR_PRE_COL_CONT); p += 14;
    EmitAbsJmp(p, g_base + RVA_DOOR_PRE_COL_SKIP); p += 14;
    return PatchRel32Jmp(RVA_DOOR_PRE_COL, 6, stub);
}

bool InstallDoorUpdateHook() {
    // 0x585F6E: 10 bytes (C7 87 F0 00 00 00 88 02 00 00 -> mov dword ptr [rdi+0xF0], 0x288)
    // Stub:
    //   sub rsp, 0x20
    //   mov rcx, rdi
    //   mov rdx, rsi
    //   mov r8,  r13
    //   mov rax, &OnDoorUpdate
    //   call rax
    //   add rsp, 0x20
    //   test al, al
    //   jne exit_label (+24 bytes: 10 + 14)
    //   mov dword ptr [rdi + 0xF0], 0x288
    //   jmp abs RVA_DOOR_UPDATE_CONT (0x585F78)
    // exit_label:
    //   jmp abs RVA_DOOR_EXIT (0x585F7A)
    uint8_t* stub = AllocStub(96);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x48, 0x83, 0xEC, 0x20});          // sub rsp, 0x20
    emit({0x48, 0x89, 0xF9});                // mov rcx, rdi
    emit({0x48, 0x89, 0xF2});                // mov rdx, rsi
    emit({0x4D, 0x89, 0xE8});                // mov r8, r13
    emit({0x48, 0xB8});                      // mov rax, imm64
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&OnDoorUpdate);
    std::memcpy(p, &fnAddr, 8); p += 8;
    emit({0xFF, 0xD0});                      // call rax
    emit({0x48, 0x83, 0xC4, 0x20});          // add rsp, 0x20
    emit({0x84, 0xC0});                      // test al, al
    emit({0x75, 0x18});                      // jne +24 (skip 10 + 14 = 24 bytes)
    emit({0xC7, 0x87, 0xF0, 0x00, 0x00, 0x00, 0x88, 0x02, 0x00, 0x00}); // mov dword ptr [rdi+0xF0], 0x288
    EmitAbsJmp(p, g_base + RVA_DOOR_UPDATE_CONT); p += 14;
    EmitAbsJmp(p, g_base + RVA_DOOR_EXIT); p += 14;
    return PatchRel32Jmp(RVA_DOOR_UPDATE, 10, stub);
}

bool InstallDoorExitHook() {
    // 0x585F7A: 7 bytes (C6 87 47 01 00 00 00)
    // Stub:
    //   sub rsp, 0x20
    //   mov rcx, rdi
    //   mov rdx, rsi
    //   mov rax, &OnDoorExit
    //   call rax
    //   add rsp, 0x20
    //   mov byte ptr [rdi + 0x147], 0
    //   jmp abs RVA_DOOR_EXIT_CONT
    uint8_t* stub = AllocStub(64);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x48, 0x83, 0xEC, 0x20});          // sub rsp, 0x20
    emit({0x48, 0x89, 0xF9});                // mov rcx, rdi
    emit({0x48, 0x89, 0xF2});                // mov rdx, rsi
    emit({0x48, 0xB8});                      // mov rax, imm64
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&OnDoorExit);
    std::memcpy(p, &fnAddr, 8); p += 8;
    emit({0xFF, 0xD0});                      // call rax
    emit({0x48, 0x83, 0xC4, 0x20});          // add rsp, 0x20
    emit({0xC6, 0x87, 0x47, 0x01, 0x00, 0x00, 0x00}); // mov byte ptr [rdi+0x147], 0
    EmitAbsJmp(p, g_base + RVA_DOOR_EXIT_CONT); p += 14;
    return PatchRel32Jmp(RVA_DOOR_EXIT, 7, stub);
}

bool InstallScriptWalkHook() {
    // 0x590016: 22 bytes (2x mov dword ptr [r14 + 0x16234/38], 0x3f800000)
    // Stub:
    //   sub rsp, 0x20
    //   mov rcx, r14
    //   mov rdx, rdi
    //   mov rax, &OnScriptWalkScale
    //   call rax
    //   add rsp, 0x20
    //   jmp abs RVA_SCRIPT_WALK_CONT
    uint8_t* stub = AllocStub(64);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x48, 0x83, 0xEC, 0x20});          // sub rsp, 0x20
    emit({0x4C, 0x89, 0xF1});                // mov rcx, r14
    emit({0x48, 0x89, 0xFA});                // mov rdx, rdi
    emit({0x48, 0xB8});                      // mov rax, imm64
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&OnScriptWalkScale);
    std::memcpy(p, &fnAddr, 8); p += 8;
    emit({0xFF, 0xD0});                      // call rax
    emit({0x48, 0x83, 0xC4, 0x20});          // add rsp, 0x20
    EmitAbsJmp(p, g_base + RVA_SCRIPT_WALK_CONT); p += 14;
    return PatchRel32Jmp(RVA_SCRIPT_WALK_SCALE, 22, stub);
}

bool InstallBombLiftHook() {
    // 0x597668: 7 bytes (44 88 AF 00 01 00 00 -> mov byte ptr [rdi+0x100], r13b)
    uint8_t* stub = AllocStub(96);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x44, 0x88, 0xAF, 0x00, 0x01, 0x00, 0x00}); // mov byte ptr [rdi+0x100], r13b
    emit({0x48, 0x83, 0xEC, 0x20});                   // sub rsp, 0x20
    emit({0x48, 0x89, 0xF9});                         // mov rcx, rdi
    emit({0x48, 0x89, 0xF2});                         // mov rdx, rsi
    emit({0x48, 0xB8});                               // mov rax, &ShouldFinishBombLift
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&ShouldFinishBombLift);
    std::memcpy(p, &fnAddr, 8); p += 8;
    emit({0xFF, 0xD0});                               // call rax
    emit({0x48, 0x83, 0xC4, 0x20});                   // add rsp, 0x20
    emit({0x84, 0xC0});                               // test al, al
    emit({0x75, 0x0E});                               // jne +14 (skip 14-byte abs jmp)
    EmitAbsJmp(p, g_base + RVA_BOMB_LIFT_CONT); p += 14;
    emit({0x4C, 0x8D, 0xA6, 0xB0, 0x4F, 0x01, 0x00}); // lea r12, [rsi + 0x14FB0]
    EmitAbsJmp(p, g_base + RVA_BOMB_LIFT_CARRY); p += 14;
    return PatchRel32Jmp(RVA_BOMB_LIFT_ATTACH, 7, stub);
}

bool InstallBombThrowHook() {
    // 0x59750E: 7 bytes (44 88 AF 01 01 00 00 -> mov byte ptr [rdi+0x101], r13b)
    uint8_t* stub = AllocStub(96);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x44, 0x88, 0xAF, 0x01, 0x01, 0x00, 0x00}); // mov byte ptr [rdi+0x101], r13b
    emit({0x48, 0x83, 0xEC, 0x20});                   // sub rsp, 0x20
    emit({0x48, 0x89, 0xF1});                         // mov rcx, rsi
    emit({0x48, 0x89, 0xEA});                         // mov rdx, rbp
    emit({0x48, 0xB8});                               // mov rax, &ShouldFinishBombThrow
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(&ShouldFinishBombThrow);
    std::memcpy(p, &fnAddr, 8); p += 8;
    emit({0xFF, 0xD0});                               // call rax
    emit({0x48, 0x83, 0xC4, 0x20});                   // add rsp, 0x20
    emit({0x84, 0xC0});                               // test al, al
    emit({0x75, 0x0E});                               // jne +14 (skip 14-byte abs jmp)
    EmitAbsJmp(p, g_base + RVA_BOMB_THROW_CONT); p += 14;
    EmitAbsJmp(p, g_base + RVA_BOMB_THROW_EXIT); p += 14;
    return PatchRel32Jmp(RVA_BOMB_THROW_REL, 7, stub);
}

bool InstallBombExplodeDmgHook() {
    // 0x161C99: 8 bytes (C7 44 24 30 F4 01 00 00 -> mov dword ptr [rsp+0x30], 500)
    // Pure register-safe stub (clobbers only dead RAX; preserves RCX, XMM2, XMM3):
    //   mov rax, &g_scaledBombDamage
    //   mov eax, dword ptr [rax]
    //   mov dword ptr [rsp + 0x30], eax
    //   jmp abs RVA_BOMB_EXPLODE_CONT (0x161CA1)
    uint8_t* stub = AllocStub(48);
    if (!stub) return false;
    uint8_t* p = stub;
    auto emit = [&](std::initializer_list<uint8_t> b) {
        for (uint8_t x : b) *p++ = x;
    };
    emit({0x48, 0xB8});                      // mov rax, imm64
    uintptr_t dmgPtr = reinterpret_cast<uintptr_t>(&g_scaledBombDamage);
    std::memcpy(p, &dmgPtr, 8); p += 8;
    emit({0x8B, 0x00});                      // mov eax, dword ptr [rax]
    emit({0x89, 0x44, 0x24, 0x30});          // mov dword ptr [rsp + 0x30], eax
    EmitAbsJmp(p, g_base + RVA_BOMB_EXPLODE_CONT); p += 14;
    return PatchRel32Jmp(RVA_BOMB_EXPLODE_DMG, 8, stub);
}

bool VerifyBytes(uintptr_t rva, const uint8_t* expected, size_t len, const char* name) {
    if (std::memcmp(reinterpret_cast<void*>(g_base + rva), expected, len) != 0) {
        LogFmt("[ERROR] Signature mismatch at %s (RVA 0x%llX) - skipping hook!", name, static_cast<unsigned long long>(rva));
        return false;
    }
    return true;
}

DWORD WINAPI InitThread(LPVOID) {
    std::string dir = GetModuleDir(g_selfMod);
    LoadConfig(dir);

    std::string logPath = dir + "KaineFullGame.log";
    g_logFile = std::fopen(logPath.c_str(), "w");

    LogFmt("=== KaineFullGame.asi starting ===");
    LogFmt("Config: Enabled=%d Model='%s' SmoothDoor=%d(%.2fs) NormalDoor=%.2f HeavyDoor=%.2f WalkScale=%.2f LadderSafety=%d SyncSaveLv=%d",
           g_cfg.enabled ? 1 : 0, g_cfg.model, g_cfg.smoothNormalDoors ? 1 : 0, g_cfg.normalDoorDuration,
           g_cfg.normalDoorDist, g_cfg.heavyDoorDist,
           g_cfg.walkRootMotionScale, g_cfg.ladderTopSafetyNet ? 1 : 0, g_cfg.syncSaveLevelDisplay ? 1 : 0);
    LogFmt("EnemyScaling: Enabled=%d Act1=%.2fx Act2(Easy/Norm)=%.2fx Act2(Hard)=%.2fx RouteE=%.2fx Flat=%.2fx",
           g_cfg.enemyScalingEnabled ? 1 : 0, g_cfg.act1HpMult, g_cfg.act2EasyNormalHpMult,
           g_cfg.act2HardHpMult, g_cfg.routeEHpMult, g_cfg.flatHpMult);

    if (!g_cfg.enabled) {
        LogFmt("Disabled in KaineFullGame.ini, exiting cleanly.");
        CloseLog();
        return 0;
    }

    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base) {
        LogFmt("[ERROR] Failed to get main module base.");
        CloseLog();
        return 0;
    }
    LogFmt("Game base = 0x%llX", static_cast<unsigned long long>(g_base));

    g_SetTransform = reinterpret_cast<FnSetTransform>(g_base + RVA_SET_TRANSFORM);

    // 1. Patch all 5 playable model slots
    char slotBuf[16]{};
    std::strncpy(slotBuf, g_cfg.model, sizeof(slotBuf) - 1);
    for (int i = 0; i < 5; ++i) {
        if (!WriteMem(g_base + RVA_MODEL_SLOTS + i * 0x10, slotBuf, 16)) {
            LogFmt("[ERROR] Failed writing model slot %d", i);
        }
    }
    LogFmt("[OK] Patched all 5 model slots -> '%s'", slotBuf);

    // 2. Allocate nearby RWX stub page
    g_codePage = AllocCodePageNear(g_base);
    if (!g_codePage) {
        LogFmt("[ERROR] Could not allocate executable page within +/-2GB of game base!");
        CloseLog();
        return 0;
    }
    LogFmt("[OK] Allocated stub page at 0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_codePage)));

    // 3. Verify signatures & install all 10 hooks (DoorUpdate before FindClipIndex so g_doorUpdateHooked is ready)
    static const uint8_t sigFindClip[]   = {0x40, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x20, 0x01, 0x00, 0x00};
    static const uint8_t sigDoorPreCol[] = {0x48, 0x8B, 0x07, 0x49, 0x8B, 0xD5};
    static const uint8_t sigDoorUpdate[] = {0xC7, 0x87, 0xF0, 0x00, 0x00, 0x00, 0x88, 0x02, 0x00, 0x00};
    static const uint8_t sigDoorExit[]   = {0xC6, 0x87, 0x47, 0x01, 0x00, 0x00, 0x00};
    static const uint8_t sigWalkScale[]  = {0x41, 0xC7, 0x86, 0x34, 0x62, 0x01, 0x00, 0x00, 0x00, 0x80, 0x3F};
    static const uint8_t sigLadderExit[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x81, 0xEC, 0x90, 0x07, 0x00, 0x00};
    static const uint8_t sigBombLift[]   = {0x44, 0x88, 0xAF, 0x00, 0x01, 0x00, 0x00};
    static const uint8_t sigBombThrow[]  = {0x44, 0x88, 0xAF, 0x01, 0x01, 0x00, 0x00};
    static const uint8_t sigBombDmg[]    = {0xC7, 0x44, 0x24, 0x30, 0xF4, 0x01, 0x00, 0x00};
    static const uint8_t sigEnemyInit[]  = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0x42, 0x48, 0x48, 0x8B, 0xFA};

    if (VerifyBytes(RVA_DOOR_PRE_COL, sigDoorPreCol, sizeof(sigDoorPreCol), "DoorPreCol")) {
        if (InstallDoorPreColHook())
            LogFmt("[OK] Hooked StateActionOpenDoor pre-collision (0x%llX)", static_cast<unsigned long long>(RVA_DOOR_PRE_COL));
    }

    if (VerifyBytes(RVA_DOOR_UPDATE, sigDoorUpdate, sizeof(sigDoorUpdate), "DoorUpdate")) {
        if (InstallDoorUpdateHook()) {
            g_doorUpdateHooked.store(true, std::memory_order_release);
            LogFmt("[OK] Hooked StateActionOpenDoor smooth walk-through (0x%llX)", static_cast<unsigned long long>(RVA_DOOR_UPDATE));
        }
    }

    if (VerifyBytes(RVA_DOOR_EXIT, sigDoorExit, sizeof(sigDoorExit), "DoorExit")) {
        if (InstallDoorExitHook())
            LogFmt("[OK] Hooked StateActionOpenDoor exit (0x%llX)", static_cast<unsigned long long>(RVA_DOOR_EXIT));
    }

    if (VerifyBytes(RVA_FIND_CLIP_INDEX, sigFindClip, sizeof(sigFindClip), "FindClipIndex")) {
        if (InstallFunctionDetour(RVA_FIND_CLIP_INDEX, sizeof(sigFindClip), reinterpret_cast<void*>(&Hook_FindClipIndex), &g_OrigFindClip))
            LogFmt("[OK] Hooked MotionBank::FindClipIndex (0x%llX)", static_cast<unsigned long long>(RVA_FIND_CLIP_INDEX));
    }

    if (VerifyBytes(RVA_SCRIPT_WALK_SCALE, sigWalkScale, sizeof(sigWalkScale), "ScriptWalkScale")) {
        if (InstallScriptWalkHook())
            LogFmt("[OK] Hooked ScriptWalk root-motion scale (0x%llX)", static_cast<unsigned long long>(RVA_SCRIPT_WALK_SCALE));
    }

    if (VerifyBytes(RVA_LADDER_ON_EXIT, sigLadderExit, sizeof(sigLadderExit), "LadderOnExit")) {
        if (InstallFunctionDetour(RVA_LADDER_ON_EXIT, sizeof(sigLadderExit), reinterpret_cast<void*>(&Hook_LadderOnExit), &g_OrigLadderExit))
            LogFmt("[OK] Hooked StateActionLadder::OnExit (0x%llX)", static_cast<unsigned long long>(RVA_LADDER_ON_EXIT));
    }

    if (VerifyBytes(RVA_BOMB_LIFT_ATTACH, sigBombLift, sizeof(sigBombLift), "BombLiftAttach")) {
        if (InstallBombLiftHook())
            LogFmt("[OK] Hooked StateActionPickObject bomb lift (0x%llX)", static_cast<unsigned long long>(RVA_BOMB_LIFT_ATTACH));
    }

    if (VerifyBytes(RVA_BOMB_THROW_REL, sigBombThrow, sizeof(sigBombThrow), "BombThrowRelease")) {
        if (InstallBombThrowHook())
            LogFmt("[OK] Hooked StateActionPickObject bomb throw/put (0x%llX)", static_cast<unsigned long long>(RVA_BOMB_THROW_REL));
    }

    if (g_cfg.enemyScalingEnabled && VerifyBytes(RVA_BOMB_EXPLODE_DMG, sigBombDmg, sizeof(sigBombDmg), "BombExplodeDmg")) {
        if (InstallBombExplodeDmgHook())
            LogFmt("[OK] Hooked CActorBomb::Explode damage scaling (0x%llX)", static_cast<unsigned long long>(RVA_BOMB_EXPLODE_DMG));
    }

    if (g_cfg.enemyScalingEnabled && VerifyBytes(RVA_ENEMY_STATUS_INIT, sigEnemyInit, sizeof(sigEnemyInit), "EnemyStatusInit")) {
        if (InstallFunctionDetour(RVA_ENEMY_STATUS_INIT, sizeof(sigEnemyInit), reinterpret_cast<void*>(&Hook_EnemyStatusInit), &g_OrigEnemyInit))
            LogFmt("[OK] Hooked EnemyStatus::Init (0x%llX)", static_cast<unsigned long long>(RVA_ENEMY_STATUS_INIT));
    }

    LogFmt("=== KaineFullGame.asi ready! ===");

    // Lightweight background sync for Save/Load preview level display (0% CPU)
    while (!g_exiting.load(std::memory_order_relaxed)) {
        SyncSaveLevelPreviewOnce();
        Sleep(500);
    }
    CloseLog();
    return 0;
}

} // namespace

#ifndef KAINE_UNIT_TEST
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        g_selfMod = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
        HANDLE h = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        g_exiting.store(true, std::memory_order_relaxed);
    }
    return TRUE;
}
#endif
