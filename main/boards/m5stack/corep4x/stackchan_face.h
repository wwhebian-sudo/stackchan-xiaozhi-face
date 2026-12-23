// StackChan style procedural face renderer for M5Stack CoreP4X (ESP32-P4).
//
// v2: everything is still drawn with native LVGL objects (no bitmap assets, no
// per-frame full-screen redraw), but the shapes and the animation model are much
// richer:
//   * eyes   : capsule sclera + pupil + specular glint, plus two alternate
//              official StackChan eye shapes (^ ^ happy arcs and > < chevrons)
//              that cross-fade with the capsule instead of snapping
//   * mouth  : real upper/lower lip pair, so opening the mouth reveals the dark
//              background between the lips instead of swapping to an oval
//   * brows  : slightly arched 3-point lines with tilt / lift / opacity
//   * motion : layered interpolation speeds (eyes fast, lips slow), asymmetric
//              blink timing, idle micro-expressions, device-state reactions and
//              a touch reaction
//
// Performance notes (learned from the CoreP4X "star raid" renderer):
//   * xiaozhi's LVGL port uses a *single* 480x50 internal-SRAM draw buffer, so
//     every invalidated pixel costs a strip flush. The face therefore never
//     moves its root container (that would invalidate the whole screen), and
//     every style/size/position write is compared against a cache first.
//   * the timer period adapts: ~30 fps while something is animating, slower when
//     the face is at rest.
#pragma once

#include <lvgl.h>

class StackChanFace {
public:
    // parent: usually lv_screen_active(); width/height: logical screen size.
    void Create(lv_obj_t* parent, int width, int height);

    // Emotion name as used by xiaozhi (neutral / happy / angry / ...).
    void SetEmotion(const char* emotion);

    // Called from the LVGL timer.
    void Tick();

    // Screen tapped: short "surprised then pleased" reaction, layered on top of
    // the current emotion so it never has to be restored afterwards.
    void Poke();

    // Optional IMU hook (LSM6DS3TR-C on CoreP4X). Not wired by default; the
    // board never calls it unless a shake handler is added.
    void NotifyMotion(float strength);

    // Idle companion: true once the face has dozed off (no interaction for 120 s).
    bool IsSleeping() const { return sleeping_; }

private:
    struct FaceState {
        float eye_w = 96.0f;
        float eye_h = 110.0f;
        float pupil_d = 40.0f;
        float pupil_dx = 0.0f;
        float pupil_dy = 0.0f;
        float converge = 0.0f;  // >0 pulls both pupils towards the nose
        float brow_l_dy = 0.0f;
        float brow_r_dy = 0.0f;
        float brow_tilt = 0.0f;  // >0 : inner end lower (angry), <0 : higher (sad)
        float brow_opa = 255.0f;
        float mouth_w = 80.0f;
        float mouth_curve = 0.62f;  // >0 : smile, <0 : frown
        float mouth_open = 0.0f;   // 0..1
        float blush = 70.0f;       // 0..255 opacity
        float wink = 0.0f;         // right eye extra closure 0..1
        int eye_alt = 0;           // 0 capsule, 1 happy arc, 2 chevron
        float eye_alt_amt = 0.0f;  // cross-fade amount for eye_alt
        float body_dy = 0.0f;      // px, idle breathing bob applied to the whole face
    };

    void BuildObjects(lv_obj_t* parent);
    void SetTarget(const char* emotion);
    void Apply(const FaceState& s, float blink_l, float blink_r);
    void UpdateEyeAlt(int kind, int amt);  // refresh the alternate eye polylines

    lv_obj_t* root_ = nullptr;
    lv_obj_t* blush_l_ = nullptr;
    lv_obj_t* blush_r_ = nullptr;
    lv_obj_t* blush2_l_ = nullptr;     // inner, brighter blush core
    lv_obj_t* blush2_r_ = nullptr;
    lv_obj_t* blush_hi_l_ = nullptr;   // anime-style little shine slash on the cheek
    lv_obj_t* blush_hi_r_ = nullptr;
    lv_obj_t* blush_hi2_l_ = nullptr;  // second parallel shine slash
    lv_obj_t* blush_hi2_r_ = nullptr;
    lv_obj_t* eye_l_ = nullptr;
    lv_obj_t* eye_r_ = nullptr;
    lv_obj_t* lash_l_ = nullptr;       // bold upper lash arc (follows the eye top)
    lv_obj_t* lash_r_ = nullptr;
    lv_obj_t* crease_l_ = nullptr;     // thin double-eyelid crease line above the lash
    lv_obj_t* crease_r_ = nullptr;
    lv_obj_t* flick1_l_ = nullptr;     // three outer-corner lashes, fanned up-out
    lv_obj_t* flick1_r_ = nullptr;
    lv_obj_t* flick2_l_ = nullptr;
    lv_obj_t* flick2_r_ = nullptr;
    lv_obj_t* flick3_l_ = nullptr;
    lv_obj_t* flick3_r_ = nullptr;
    lv_obj_t* nose_ = nullptr;         // tiny soft nose dot
    lv_obj_t* tongue_ = nullptr;       // pink tongue visible through open lips
    lv_obj_t* pupil_l_ = nullptr;
    lv_obj_t* pupil_r_ = nullptr;
    lv_obj_t* glint_l_ = nullptr;
    lv_obj_t* glint_r_ = nullptr;
    lv_obj_t* glint_s_l_ = nullptr;    // small secondary sparkle (bottom-left of pupil)
    lv_obj_t* glint_s_r_ = nullptr;
    lv_obj_t* glint_t_l_ = nullptr;    // tiny third sparkle near the right edge
    lv_obj_t* glint_t_r_ = nullptr;
    lv_obj_t* alt_l_ = nullptr;
    lv_obj_t* alt_r_ = nullptr;
    lv_obj_t* mouth_top_ = nullptr;
    lv_obj_t* mouth_bot_ = nullptr;
    lv_obj_t* brow_l_ = nullptr;
    lv_obj_t* brow_r_ = nullptr;
    lv_timer_t* timer_ = nullptr;

    int w_ = 480;
    int h_ = 480;
    float scale_ = 1.0f;

    FaceState cur_{};
    FaceState tgt_{};
    float base_mouth_open_ = 0.0f;

    // animation bookkeeping
    float blink_phase_ = -1.0f;  // <0 : idle, >=0 : in progress 0..1
    float blink_wait_ = 2.0f;
    float blink_len_ = 0.17f;
    bool blink_double_ = false;
    float speak_time_ = 0.0f;
    float gaze_time_ = 0.0f;
    float gaze_x_ = 0.0f;
    float gaze_y_ = 0.0f;
    float poke_ = 0.0f;    // 1 -> 0 after a tap
    float motion_ = 0.0f;  // IMU shake envelope
    int last_tick_ms_ = 0;

    // idle micro-expression
    int micro_kind_ = 0;
    float micro_t_ = 0.0f;    // remaining seconds
    float micro_len_ = 0.5f;
    float micro_amp_ = 0.0f;  // triangular envelope 0..1
    float micro_wait_ = 6.0f;

    // cached applied values, to avoid needless invalidation
    int a_ew_ = -1, a_eh_l_ = -1, a_eh_r_ = -1;
    int a_er_l_ = -1, a_er_r_ = -1, a_eopa_ = -1;
    int a_pd_ = -1, a_pdx_l_ = 0, a_pdy_l_ = 0, a_pdx_r_ = 0, a_pdy_r_ = 0;
    int a_popa_ = -1, a_alt_opa_ = -1, a_alt_kind_ = -1, a_alt_key_ = -1;
    int a_bopa_ = -1, a_blush_opa_ = -1, a_blush_d_ = -1;
    int a_mouth_key_ = 0, a_period_ = 0;
    // breathing bob: the y offset has to be part of the caches, otherwise the
    // cached objects would stay put while the face "breathes" around them.
    int a_eye_dy_ = 0, a_blush_dy_ = 0, a_mouth_dy_ = 0;

    // Idle companion state: seconds since the last interaction, used for the
    // sleepy -> sleep transition borrowed from the StackChan idle firmware.
    float quiet_t_ = 0.0f;
    bool sleeping_ = false;

    lv_point_precise_t alt_pts_l_[9]{};
    lv_point_precise_t alt_pts_r_[9]{};
    lv_point_precise_t mouth_top_pts_[15]{};
    lv_point_precise_t mouth_bot_pts_[15]{};
    lv_point_precise_t brow_l_pts_[9]{};
    lv_point_precise_t brow_r_pts_[9]{};
    lv_point_precise_t lash_l_pts_[11]{};
    lv_point_precise_t lash_r_pts_[11]{};
    lv_point_precise_t crease_l_pts_[9]{};
    lv_point_precise_t crease_r_pts_[9]{};
    lv_point_precise_t flick1_l_pts_[3]{};
    lv_point_precise_t flick1_r_pts_[3]{};
    lv_point_precise_t flick2_l_pts_[3]{};
    lv_point_precise_t flick2_r_pts_[3]{};
    lv_point_precise_t flick3_l_pts_[3]{};
    lv_point_precise_t flick3_r_pts_[3]{};
    lv_point_precise_t blush_hi_l_pts_[2]{};
    lv_point_precise_t blush_hi_r_pts_[2]{};
    lv_point_precise_t blush_hi2_l_pts_[2]{};
    lv_point_precise_t blush_hi2_r_pts_[2]{};

    // caches for the girl-style extras
    int a_lash_ew_ = -1, a_lash_ehl_ = -1, a_lash_ehr_ = -1, a_lash_cy_ = -1, a_lash_opa_ = -1;
    int a_blush2_opa_ = -1, a_blush_hi_opa_ = -1, a_blush_in_d_ = -1;
    int a_tongue_key_ = -1;
};
