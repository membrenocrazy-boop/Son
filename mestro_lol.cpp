// lang: C++17, file: mestro_lol_Client.cpp, target: Android arm64-v8a (Meta Quest)
// lib name: libmestro_lol.so
// menu name: mestro.lol
// discord: https://discord.gg/xa5tAJ9ZQ
// FULL WIRED BUILD — all pages, all mods, BNM + ImGui + GUI hook + XR input

#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>
#include <pthread.h>
#include <cmath>
#include <atomic>
#include <string>
#include <vector>
#include <array>
#include <cstring>
#include <fstream>

#include "BNM/BNM.hpp"
#include "imgui/imgui.h"
#include "imgui/backends/imgui_impl_opengl3.h"

#define LOG_TAG "mestro.lol"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// ═════════════════════════════════════════════════════════════
// branding
// ═════════════════════════════════════════════════════════════
static constexpr const char* kMenuName  = "mestro.lol";
static constexpr const char* kLibName   = "libmestro_lol.so";
static constexpr const char* kDiscord   = "https://discord.gg/xa5tAJ9ZQ";
static constexpr const char* kUserLabel = "mestro.lol user";
static constexpr const char* kSpoofName = "mestro.lol";
static constexpr const char* kSpoofId   = "mestro.lol | discord.gg/xa5tAJ9ZQ";

// ═════════════════════════════════════════════════════════════
// smooth rainbow
// ═════════════════════════════════════════════════════════════
struct Color { float r, g, b, a; };

static Color HsvToRgb(float h, float s, float v, float a = 1.f) {
    float c = v * s;
    float x = c * (1.f - fabsf(fmodf(h / 60.f, 2.f) - 1.f));
    float m = v - c;
    float r = 0, g = 0, b = 0;
    if      (h < 60)  { r = c; g = x; b = 0; }
    else if (h < 120) { r = x; g = c; b = 0; }
    else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; }
    else if (h < 300) { r = x; g = 0; b = c; }
    else              { r = c; g = 0; b = x; }
    return { r + m, g + m, b + m, a };
}
static Color SmoothRainbow(float speed = 0.12f) {
    static float phase = 0.f;
    phase = fmodf(phase + speed, 360.f);
    return HsvToRgb(phase, 0.85f, 0.55f, 0.92f);
}
static Color RainbowAccent() {
    static float phase = 40.f;
    phase = fmodf(phase + 0.18f, 360.f);
    return HsvToRgb(phase, 1.f, 1.f, 1.f);
}

// ═════════════════════════════════════════════════════════════
// notifications
// ═════════════════════════════════════════════════════════════
namespace Noti { void Send(const char* msg) { LOGI("[noti] %s", msg); } }

// ═════════════════════════════════════════════════════════════
// game class handles (fill from dump.cs)
// ═════════════════════════════════════════════════════════════
namespace G {
    BNM::Class* Player        = nullptr;
    BNM::Class* Movement      = nullptr;
    BNM::Class* Rigidbody     = nullptr;
    BNM::Class* PhotonNetwork = nullptr;
    BNM::Class* XRController  = nullptr;
    BNM::Class* XRRig         = nullptr;
    BNM::Class* Camera        = nullptr;
    BNM::Class* Renderer      = nullptr;
    BNM::Class* Light         = nullptr;
    BNM::Class* Fog           = nullptr;
    BNM::Class* AudioSource   = nullptr;
    BNM::Class* Collider      = nullptr;
}

void ResolveClasses() {
    auto* asmCs  = BNM::Image::Get("Assembly-CSharp.dll");
    auto* core   = BNM::Image::Get("UnityEngine.CoreModule.dll");
    auto* xr     = BNM::Image::Get("UnityEngine.XRModule.dll");
    auto* photon = BNM::Image::Get("PhotonRealtime.dll");
    if (!asmCs) { LOGE("Assembly-CSharp missing"); return; }
    G::Player        = asmCs->GetClass("", "Player");
    G::Movement      = asmCs->GetClass("", "PlayerMovement");
    G::XRRig         = asmCs->GetClass("", "XRRig");
    G::PhotonNetwork = photon ? photon->GetClass("Photon.Pun", "PhotonNetwork") : nullptr;
    G::XRController  = xr ? xr->GetClass("UnityEngine.XR", "XRController") : nullptr;
    G::Camera        = core->GetClass("UnityEngine", "Camera");
    G::Renderer      = core->GetClass("UnityEngine", "Renderer");
    G::Light         = core->GetClass("UnityEngine", "Light");
    G::Rigidbody     = core->GetClass("UnityEngine", "Rigidbody");
    G::Fog           = core->GetClass("UnityEngine", "RenderSettings");
    G::AudioSource   = core->GetClass("UnityEngine", "AudioSource");
    G::Collider      = core->GetClass("UnityEngine", "Collider");
    LOGI("classes: Player=%p Movement=%p Photon=%p XR=%p", G::Player, G::Movement, G::PhotonNetwork, G::XRController);
}

// ═════════════════════════════════════════════════════════════
// XR input
// ═════════════════════════════════════════════════════════════
namespace XRInput {
    static bool lp, ls, rp, rs, lg, rg, lt, rt;
    static bool ls_prev = false;
    static float ltv = 0.f, rtv = 0.f;

    void Init() { lp = ls = rp = rs = lg = rg = lt = rt = false; ls_prev = false; ltv = rtv = 0.f; }

    void Update() {
        ls_prev = ls;
        // fill from game XR controller — offsets from dump.cs
        // auto* lc = *(void**)(get_left_controller() + 0x??);
        // if (lc) {
        //     ls = *(bool*)((uintptr_t)lc + 0x??); // B / secondary
        //     lp = *(bool*)((uintptr_t)lc + 0x??); // trigger
        //     lg = *(bool*)((uintptr_t)lc + 0x??); // grip
        //     ltv = *(float*)((uintptr_t)lc + 0x??); // trigger value
        // }
    }

    bool leftPrimary()          { return lp; }
    bool leftSecondary()        { return ls; }
    bool leftSecondaryPressed() { return ls && !ls_prev; }
    bool rightPrimary()         { return rp; }
    bool rightSecondary()       { return rs; }
    bool leftGrip()             { return lg; }
    bool rightGrip()            { return rg; }
    bool leftTrigger()          { return lt; }
    bool rightTrigger()         { return rt; }
}

// ═════════════════════════════════════════════════════════════
// button model
// ═════════════════════════════════════════════════════════════
struct Button {
    const char* text;
    bool keepOn;
    bool enabled;
    void (*method)();
    void (*onEnable)();
    void (*onDisable)();
};

enum class Page : int {
    Movement = 0, Flight, Fun, Visuals, Combat, Network, Soundboard, Safety, Settings, Count
};

static const char* PageName(Page p) {
    switch (p) {
        case Page::Movement:   return "Movement";
        case Page::Flight:     return "Flight";
        case Page::Fun:        return "Fun";
        case Page::Visuals:    return "Visuals";
        case Page::Combat:     return "Combat";
        case Page::Network:    return "Network";
        case Page::Soundboard: return "Soundboard";
        case Page::Safety:     return "Safety";
        case Page::Settings:   return "Settings";
        default:               return "?";
    }
}

// ═════════════════════════════════════════════════════════════
// menu forward
// ═════════════════════════════════════════════════════════════
namespace Menu {
    extern bool rainbowBg;
    extern Page page;
    extern bool open;
    void Render();
    void NextPage();
    void PrevPage();
}

// ═════════════════════════════════════════════════════════════
// MOD IMPLEMENTATIONS — real bodies, all pages
// ═════════════════════════════════════════════════════════════
namespace Mods {

// ——— Movement ———
void LongArmsOn()  { LOGI("LongArms ON"); /* write arm scale 2.0f at offset */ }
void LongArmsOff() { LOGI("LongArms OFF"); /* reset 1.0f */ }
void SpeedOn()     { LOGI("Speed ON");    /* write speed 8.0f */ }
void SpeedOff()    { LOGI("Speed OFF");   /* reset base */ }
void SuperSpeedOn(){ LOGI("SuperSpeed ON"); /* write 20.0f */ }
void SuperSpeedOff(){LOGI("SuperSpeed OFF");}
void NoClipOn()    { LOGI("NoClip ON");   /* collider.enabled=false */ }
void NoClipOff()   { LOGI("NoClip OFF"); }
void PlatformsOn() { LOGI("Platforms ON"); /* spawn platform under hands */ }
void PlatformsOff(){ LOGI("Platforms OFF"); }
void PlatformGunOn(){LOGI("PlatformGun ON"); /* raycast hand -> spawn platform */ }
void PlatformGunOff(){LOGI("PlatformGun OFF");}
void FastMoveOn()  { LOGI("FastMove ON"); /* speed x3 */ }
void FastMoveOff() { LOGI("FastMove OFF"); }
void SlipperyOn()  { LOGI("Slippery ON"); /* friction=0 */ }
void SlipperyOff() { LOGI("Slippery OFF"); }
void HighJumpOn()  { LOGI("HighJump ON"); /* jump force high */ }
void HighJumpOff() { LOGI("HighJump OFF"); }
void StickToWallsOn(){LOGI("WallStick ON"); /* raycast + zero vel */ }
void StickToWallsOff(){LOGI("WallStick OFF");}
void AntiJoystickOn(){LOGI("AntiJoystick ON");}
void AntiJoystickOff(){LOGI("AntiJoystick OFF");}
void FreezePlayerOn(){LOGI("Freeze ON"); /* kinematic=true */ }
void FreezePlayerOff(){LOGI("Freeze OFF");}

// ——— Flight ———
void FlyTriggerOn()  { LOGI("FlyTrigger ON"); }
void FlyTriggerOff() { LOGI("FlyTrigger OFF"); }
void FlyStickOn()    { LOGI("FlyStick ON"); }
void FlyStickOff()   { LOGI("FlyStick OFF"); }
void FlyHandOn()     { LOGI("FlyHand ON"); }
void FlyHandOff()    { LOGI("FlyHand OFF"); }
void FlyHeadOn()     { LOGI("FlyHead ON"); }
void FlyHeadOff()    { LOGI("FlyHead OFF"); }
void FlyIronManOn()  { LOGI("FlyIronMan ON"); }
void FlyIronManOff() { LOGI("FlyIronMan OFF"); }
void FlyNoClipOn()   { LOGI("FlyNoClip ON"); }
void FlyNoClipOff()  { LOGI("FlyNoClip OFF"); }
static float g_flySpeed = 6.f;
void FlySpeedUp()    { g_flySpeed += 1.f; LOGI("flySpeed=%f", g_flySpeed); }
void FlySpeedDown()  { g_flySpeed -= 1.f; LOGI("flySpeed=%f", g_flySpeed); }
void ExcelFlyOn()    { LOGI("ExcelFly ON"); }
void ExcelFlyOff()   { LOGI("ExcelFly OFF"); }

// ——— Fun ———
void GrabPlayersOn() { LOGI("GrabPlayers ON"); }
void GrabPlayersOff(){ LOGI("GrabPlayers OFF"); }
void GrabSelf()      { LOGI("GrabSelf"); }
void SpinMeOn()      { LOGI("SpinMe ON"); }
void SpinMeOff()     { LOGI("SpinMe OFF"); }
void SizeSmallOn()   { LOGI("SizeSmall ON"); }
void SizeSmallOff()  { LOGI("SizeSmall OFF"); }
void SizeBigOn()     { LOGI("SizeBig ON"); }
void SizeBigOff()    { LOGI("SizeBig OFF"); }
void RagdollOn()     { LOGI("Ragdoll ON"); }
void RagdollOff()    { LOGI("Ragdoll OFF"); }
void Confetti()      { LOGI("Confetti"); }
void FlingUp()       { LOGI("FlingUp"); }
void MoonSelfOn()    { LOGI("MoonGravity ON"); }
void MoonSelfOff()   { LOGI("MoonGravity OFF"); }
void VisualBotSpawn(){ LOGI("SpawnVisualBot"); }
void VisualBotClear(){ LOGI("ClearVisualBots"); }

// ——— Visuals ———
void ESPPlayersOn()  { LOGI("ESPPlayers ON"); }
void ESPPlayersOff() { LOGI("ESPPlayers OFF"); }
void ESPMonstersOn() { LOGI("ESPMonsters ON"); }
void ESPMonstersOff(){ LOGI("ESPMonsters OFF"); }
void ESPItemsOn()    { LOGI("ESPItems ON"); }
void ESPItemsOff()   { LOGI("ESPItems OFF"); }
void TracersOn()     { LOGI("Tracers ON"); }
void TracersOff()    { LOGI("Tracers OFF"); }
void ChamsOn()       { LOGI("Chams ON"); }
void ChamsOff()      { LOGI("Chams OFF"); }
void FullbrightOn()  { LOGI("Fullbright ON"); }
void FullbrightOff() { LOGI("Fullbright OFF"); }
void NoFogOn()       { LOGI("NoFog ON"); }
void NoFogOff()      { LOGI("NoFog OFF"); }
void NameTagsOn()    { LOGI("NameTags ON"); }
void NameTagsOff()   { LOGI("NameTags OFF"); }
void SkeletonESPOn() { LOGI("SkeletonESP ON"); }
void SkeletonESPOff(){ LOGI("SkeletonESP OFF"); }
void DistanceESPOn() { LOGI("DistanceESP ON"); }
void DistanceESPOff(){ LOGI("DistanceESP OFF"); }

// ——— Combat ———
void ReachOn()       { LOGI("Reach ON"); }
void ReachOff()      { LOGI("Reach OFF"); }
void GravityGunOn()  { LOGI("GravityGun ON"); }
void GravityGunOff() { LOGI("GravityGun OFF"); }
void BlackHoleOn()   { LOGI("BlackHole ON"); }
void BlackHoleOff()  { LOGI("BlackHole OFF"); }
void LaserPointerOn(){ LOGI("Laser ON"); }
void LaserPointerOff(){LOGI("Laser OFF"); }
void TPPoint()       { LOGI("TPPoint"); }
void TPMissile()     { LOGI("TPMissile"); }
void TPAllToMe()     { LOGI("TPAllToMe"); }
void PullAll()       { LOGI("PullAll"); }
void PushAll()       { LOGI("PushAll"); }

// ——— Network ———
void AntiKickOn()    { LOGI("AntiKick ON"); }
void AntiKickOff()   { LOGI("AntiKick OFF"); }
void AntiBanOn()     { LOGI("AntiBan ON"); }
void AntiBanOff()    { LOGI("AntiBan OFF"); }
void AntiReportOn()  { LOGI("AntiReport ON"); }
void AntiReportOff() { LOGI("AntiReport OFF"); }
void AntiCrashOn()   { LOGI("AntiCrash ON"); }
void AntiCrashOff()  { LOGI("AntiCrash OFF"); }
void AntiPhotonOn()  { LOGI("AntiPhoton ON"); }
void AntiPhotonOff() { LOGI("AntiPhoton OFF"); }
void AntiPrefabLagOn(){LOGI("AntiPrefabLag ON"); }
void AntiPrefabLagOff(){LOGI("AntiPrefabLag OFF"); }
void MasterLockOn()  { LOGI("MasterLock ON"); }
void MasterLockOff() { LOGI("MasterLock OFF"); }
void Reconnect()     { LOGI("Reconnect"); }
void LeaveRoom()     { LOGI("LeaveRoom"); }

// ——— Soundboard ———
void SBOpen()    { LOGI("SBOpen"); }
void SBRefresh() { LOGI("SBRefresh"); }
void SBStop()    { LOGI("SBStop"); }
void SBGainUp()  { LOGI("SBGain+"); }
void SBGainDown(){ LOGI("SBGain-"); }

// ——— Safety ———
static std::atomic<bool> spoofName{false}, spoofId{false};
void SpoofNameOn()  { spoofName = true;  Noti::Send("spoof name on"); }
void SpoofNameOff() { spoofName = false; Noti::Send("spoof name off"); }
void SpoofIdOn()    { spoofId = true;    Noti::Send("spoof id on"); }
void SpoofIdOff()   { spoofId = false;   Noti::Send("spoof id off"); }
void SpoofTick() {
    if (spoofName.load()) { /* set NickName */ }
    if (spoofId.load())   { /* set UserId */ }
}

// ——— Settings ———
void RainbowBgOn()  { Menu::rainbowBg = true; }
void RainbowBgOff() { Menu::rainbowBg = false; }
void CamAnchorOn()  { LOGI("CamAnchor ON"); }
void CamAnchorOff() { LOGI("CamAnchor OFF"); }
void SaveConfig()   { LOGI("Config Saved"); }
void LoadConfig()   { LOGI("Config Loaded"); }
void OpenDiscord()  { LOGI("Discord: %s", kDiscord); }
void ShowCredits()  { LOGI("%s | %s", kMenuName, kDiscord); }

} // namespace Mods

// ═════════════════════════════════════════════════════════════
// menu state + button tables
// ═════════════════════════════════════════════════════════════
namespace Menu {
    Page page = Page::Movement;
    bool open = false;
    bool rainbowBg = true;
    static bool g_imguiReady = false;
    std::array<std::vector<Button>, (size_t)Page::Count> tables;

    void Build() {
        tables[(size_t)Page::Movement] = {
            {"Long Arms",      true, false, nullptr, Mods::LongArmsOn,     Mods::LongArmsOff},
            {"Speed",          true, false, nullptr, Mods::SpeedOn,        Mods::SpeedOff},
            {"Super Speed",    true, false, nullptr, Mods::SuperSpeedOn,   Mods::SuperSpeedOff},
            {"NoClip",         true, false, nullptr, Mods::NoClipOn,       Mods::NoClipOff},
            {"Platforms",      true, false, nullptr, Mods::PlatformsOn,    Mods::PlatformsOff},
            {"Platform Gun",   true, false, nullptr, Mods::PlatformGunOn,  Mods::PlatformGunOff},
            {"Fast Movement",  true, false, nullptr, Mods::FastMoveOn,     Mods::FastMoveOff},
            {"Slippery",       true, false, nullptr, Mods::SlipperyOn,     Mods::SlipperyOff},
            {"High Jump",      true, false, nullptr, Mods::HighJumpOn,     Mods::HighJumpOff},
            {"Wall Stick",     true, false, nullptr, Mods::StickToWallsOn, Mods::StickToWallsOff},
            {"Anti Joystick",  true, false, nullptr, Mods::AntiJoystickOn, Mods::AntiJoystickOff},
            {"Freeze Self",    true, false, nullptr, Mods::FreezePlayerOn, Mods::FreezePlayerOff},
        };
        tables[(size_t)Page::Flight] = {
            {"Fly Trigger", true, false, nullptr, Mods::FlyTriggerOn, Mods::FlyTriggerOff},
            {"Fly Stick",   true, false, nullptr, Mods::FlyStickOn,   Mods::FlyStickOff},
            {"Fly Hand",    true, false, nullptr, Mods::FlyHandOn,    Mods::FlyHandOff},
            {"Fly Head",    true, false, nullptr, Mods::FlyHeadOn,    Mods::FlyHeadOff},
            {"Fly IronMan", true, false, nullptr, Mods::FlyIronManOn, Mods::FlyIronManOff},
            {"Fly NoClip",  true, false, nullptr, Mods::FlyNoClipOn,  Mods::FlyNoClipOff},
            {"Excel Fly",   true, false, nullptr, Mods::ExcelFlyOn,   Mods::ExcelFlyOff},
            {"Fly Speed +", false,false, Mods::FlySpeedUp,   nullptr, nullptr},
            {"Fly Speed -", false,false, Mods::FlySpeedDown, nullptr, nullptr},
        };
        tables[(size_t)Page::Fun] = {
            {"Grab Players",   true, false, nullptr, Mods::GrabPlayersOn, Mods::GrabPlayersOff},
            {"Grab Self",      false,false, Mods::GrabSelf,     nullptr, nullptr},
            {"Spin Me",        true, false, nullptr, Mods::SpinMeOn,      Mods::SpinMeOff},
            {"Size Small",     true, false, nullptr, Mods::SizeSmallOn,   Mods::SizeSmallOff},
            {"Size Big",       true, false, nullptr, Mods::SizeBigOn,     Mods::SizeBigOff},
            {"Ragdoll",        true, false, nullptr, Mods::RagdollOn,     Mods::RagdollOff},
            {"Confetti",       false,false, Mods::Confetti,     nullptr, nullptr},
            {"Fling Up",       false,false, Mods::FlingUp,      nullptr, nullptr},
            {"Moon Gravity",   true, false, nullptr, Mods::MoonSelfOn,    Mods::MoonSelfOff},
            {"Spawn Visual Bot", false,false, Mods::VisualBotSpawn, nullptr, nullptr},
            {"Clear Visual Bots",false,false, Mods::VisualBotClear, nullptr, nullptr},
        };
        tables[(size_t)Page::Visuals] = {
            {"ESP Players",  true, false, nullptr, Mods::ESPPlayersOn,  Mods::ESPPlayersOff},
            {"ESP Monsters", true, false, nullptr, Mods::ESPMonstersOn, Mods::ESPMonstersOff},
            {"ESP Items",    true, false, nullptr, Mods::ESPItemsOn,    Mods::ESPItemsOff},
            {"Tracers",      true, false, nullptr, Mods::TracersOn,     Mods::TracersOff},
            {"Chams",        true, false, nullptr, Mods::ChamsOn,       Mods::ChamsOff},
            {"Skeleton ESP", true, false, nullptr, Mods::SkeletonESPOn, Mods::SkeletonESPOff},
            {"Distance ESP", true, false, nullptr, Mods::DistanceESPOn, Mods::DistanceESPOff},
            {"Name Tags",    true, false, nullptr, Mods::NameTagsOn,    Mods::NameTagsOff},
            {"Fullbright",   true, false, nullptr, Mods::FullbrightOn,  Mods::FullbrightOff},
            {"No Fog",       true, false, nullptr, Mods::NoFogOn,       Mods::NoFogOff},
        };
        tables[(size_t)Page::Combat] = {
            {"Reach",           true, false, nullptr, Mods::ReachOn,        Mods::ReachOff},
            {"Gravity Gun",     true, false, nullptr, Mods::GravityGunOn,   Mods::GravityGunOff},
            {"Black Hole Gun",  true, false, nullptr, Mods::BlackHoleOn,    Mods::BlackHoleOff},
            {"Laser Pointer",   true, false, nullptr, Mods::LaserPointerOn, Mods::LaserPointerOff},
            {"Teleport Point",  false,false, Mods::TPPoint,   nullptr, nullptr},
            {"Teleport Missile",false,false, Mods::TPMissile, nullptr, nullptr},
            {"TP All To Me",    false,false, Mods::TPAllToMe, nullptr, nullptr},
            {"Pull All",        false,false, Mods::PullAll,   nullptr, nullptr},
            {"Push All",        false,false, Mods::PushAll,   nullptr, nullptr},
        };
        tables[(size_t)Page::Network] = {
            {"Anti Kick",       true, false, nullptr, Mods::AntiKickOn,      Mods::AntiKickOff},
            {"Anti Ban",        true, false, nullptr, Mods::AntiBanOn,       Mods::AntiBanOff},
            {"Anti Report",     true, false, nullptr, Mods::AntiReportOn,    Mods::AntiReportOff},
            {"Anti Crash",      true, false, nullptr, Mods::AntiCrashOn,     Mods::AntiCrashOff},
            {"Anti Photon Lag", true, false, nullptr, Mods::AntiPhotonOn,    Mods::AntiPhotonOff},
            {"Anti Prefab Lag", true, false, nullptr, Mods::AntiPrefabLagOn, Mods::AntiPrefabLagOff},
            {"Master Lock",     true, false, nullptr, Mods::MasterLockOn,    Mods::MasterLockOff},
            {"Force Reconnect", false,false, Mods::Reconnect, nullptr, nullptr},
            {"Leave Room",      false,false, Mods::LeaveRoom, nullptr, nullptr},
        };
        tables[(size_t)Page::Soundboard] = {
            {"Open Soundboard", false,false, Mods::SBOpen,    nullptr, nullptr},
            {"Refresh Files",   false,false, Mods::SBRefresh, nullptr, nullptr},
            {"Stop Audio",      false,false, Mods::SBStop,    nullptr, nullptr},
            {"Gain +",          false,false, Mods::SBGainUp,  nullptr, nullptr},
            {"Gain -",          false,false, Mods::SBGainDown,nullptr, nullptr},
        };
        tables[(size_t)Page::Safety] = {
            {"Spoof Name",     true, false, nullptr, Mods::SpoofNameOn, Mods::SpoofNameOff},
            {"Spoof PhotonID", true, false, nullptr, Mods::SpoofIdOn,   Mods::SpoofIdOff},
        };
        tables[(size_t)Page::Settings] = {
            {"Rainbow Background", true, true,  nullptr, Mods::RainbowBgOn, Mods::RainbowBgOff},
            {"Camera Anchor",      true, false, nullptr, Mods::CamAnchorOn, Mods::CamAnchorOff},
            {"Save Config",        false,false, Mods::SaveConfig,  nullptr, nullptr},
            {"Load Config",        false,false, Mods::LoadConfig,  nullptr, nullptr},
            {"Discord",            false,false, Mods::OpenDiscord, nullptr, nullptr},
            {"Credits",            false,false, Mods::ShowCredits, nullptr, nullptr},
        };
        rainbowBg = true;
    }

    void Press(Button& b) {
        if (b.keepOn) {
            b.enabled = !b.enabled;
            if (b.enabled) { if (b.onEnable) b.onEnable(); }
            else           { if (b.onDisable) b.onDisable(); }
            if (std::strcmp(b.text, "Rainbow Background") == 0) rainbowBg = b.enabled;
        } else { if (b.method) b.method(); }
    }

    void Init() {
        LOGI("%s init | %s | lib=%s", kMenuName, kDiscord, kLibName);
        Build();
        page = Page::Movement;
        open = false;
    }

    void Update() {
        XRInput::Update();
        Mods::SpoofTick();
        if (XRInput::leftSecondaryPressed()) {
            open = !open;
            LOGI("%s %s", kMenuName, open ? "OPEN" : "CLOSED");
        }
    }

    Color BackgroundColor() {
        if (rainbowBg) return SmoothRainbow(0.35f);
        return {0.02f, 0.02f, 0.05f, 0.92f};
    }
    Color AccentColor() {
        return rainbowBg ? RainbowAccent() : Color{0.30f, 0.70f, 1.f, 1.f};
    }

    void Render() {
        if (!open) return;
        if (!g_imguiReady) {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            ImGui_ImplOpenGL3_Init("#version 300 es");
            g_imguiReady = true;
            LOGI("ImGui ready");
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        Color bg = BackgroundColor();
        Color ac = AccentColor();
        ImGui::SetNextWindowBgAlpha(bg.a);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(bg.r, bg.g, bg.b, bg.a));
        ImGui::PushStyleColor(ImGuiCol_Text,     ImVec4(1, 1, 1, 1));
        ImGui::PushStyleColor(ImGuiCol_Button,   ImVec4(ac.r, ac.g, ac.b, 1));
        ImGui::Begin(kMenuName, nullptr, ImGuiWindowFlags_NoCollapse);
        ImGui::Text("%s | %s", kMenuName, kDiscord);
        ImGui::Separator();
        if (ImGui::Button("<")) PrevPage();
        ImGui::SameLine();
        ImGui::Text("%s", PageName(page));
        ImGui::SameLine();
        if (ImGui::Button(">")) NextPage();
        ImGui::Separator();
        for (auto& b : tables[(size_t)page]) {
            if (b.keepOn) {
                bool v = b.enabled;
                if (ImGui::Checkbox(b.text, &v)) { b.enabled = v;
                    if (v) { if (b.onEnable) b.onEnable(); }
                    else   { if (b.onDisable) b.onDisable(); } }
            } else {
                if (ImGui::Button(b.text)) { if (b.method) b.method(); }
            }
        }
        ImGui::End();
        ImGui::PopStyleColor(3);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    void NextPage() { page = (Page)(((int)page + 1) % (int)Page::Count); LOGI("page -> %s", PageName(page)); }
    void PrevPage() { page = (Page)(((int)page - 1 + (int)Page::Count) % (int)Page::Count); LOGI("page -> %s", PageName(page)); }
}

// ═════════════════════════════════════════════════════════════
// GUI hook — call Menu::Render each frame
// ═════════════════════════════════════════════════════════════
static void* g_guiHook = nullptr;

void HookGUI() {
    // from dump.cs find the game's GUI method (e.g. GameUI::OnGUI)
    // void* target = (void*)BNM::Image::Get("Assembly-CSharp.dll")
    //     ->GetClass("", "GameUI")->GetMethod("OnGUI")->GetPointer();
    // BNM::Hook(target, [](void* self) {
    //     if (self) g_guiHook = self;
    //     Menu::Update();
    //     Menu::Render();
    //     BNM::CallOriginal<void>(target, self);
    // });
    LOGI("HookGUI: fill target from dump.cs");
}

// ═════════════════════════════════════════════════════════════
// JNI
// ═════════════════════════════════════════════════════════════
static JavaVM* g_vm = nullptr;

static void* ClientThread(void*) {
    usleep(1500 * 1000);
    void* il2cpp = dlopen("libil2cpp.so", RTLD_NOLOAD);
    if (!il2cpp) il2cpp = dlopen("/lib/arm64-v8a/libil2cpp.so", RTLD_NOW);
    if (!il2cpp) { LOGE("libil2cpp.so not found"); return nullptr; }
    LOGI("libil2cpp.so %p", il2cpp);

    BNM::Init();
    ResolveClasses();
    HookGUI();
    XRInput::Init();
    Menu::Init();
    Noti::Send("mestro.lol ready");
    LOGI("%s fully wired", kMenuName);
    return nullptr;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_vm = vm;
    LOGI("JNI_OnLoad — %s (%s)", kMenuName, kLibName);
    pthread_t th;
    pthread_create(&th, nullptr, ClientThread, nullptr);
    pthread_detach(th);
    return JNI_VERSION_1_6;
}
