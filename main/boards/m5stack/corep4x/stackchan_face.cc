#include "stackchan_face.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "application.h"
#include "audio_service.h"
#include "device_state.h"
#include "esp_log.h"

static const char* kTag = "StackChanFace";

// Set to 0 once the face is confirmed visible on the panel.
#ifndef STACKCHAN_FACE_DIAG
#define STACKCHAN_FACE_DIAG 1
#endif

namespace {

constexpr uint32_t kColFace = 0xFFFFFF;
constexpr uint32_t kColEyeBot = 0xFFECF2;   // soft rosy tint at the bottom of the sclera
constexpr uint32_t kColPupil = 0x18121E;    // deep plum (top of iris gradient)
constexpr uint32_t kColPupilBot = 0x5E3852; // lighter plum at the bottom of the iris
constexpr uint32_t kColGlint = 0xFFFFFF;
constexpr uint32_t kColBlush = 0xFF698C;    // outer, soft part of the cheek glow
constexpr uint32_t kColBlushIn = 0xFF7898;  // inner, brighter cheek core
constexpr uint32_t kColBlushHi = 0xFFE0E8;  // little shine slash on the cheek
constexpr uint32_t kColNose = 0xFFD2DE;     // tiny nose dot
constexpr uint32_t kColTongueTop = 0xFF93AC;  // tongue gradient top
constexpr uint32_t kColTongueBot = 0xFF6F88;  // tongue gradient bottom

inline float Clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline int Clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

lv_obj_t* MakeBox(lv_obj_t* parent, int w, int h, uint32_t color, lv_opa_t opa, int radius) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    return o;
}

lv_obj_t* MakeLine(lv_obj_t* parent, uint32_t color, int width) {
    lv_obj_t* l = lv_line_create(parent);
    lv_obj_remove_style_all(l);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_set_style_line_opa(l, LV_OPA_COVER, 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(l, 0, 0);
    return l;
}

}  // namespace

// ---------------------------------------------------------------------------
// construction
// ---------------------------------------------------------------------------

void StackChanFace::Create(lv_obj_t* parent, int width, int height) {
    w_ = width;
    h_ = height;
    scale_ = (float)width / 480.0f;

    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, w_, h_);
    lv_obj_set_pos(root_, 0, 0);
    // Official StackChan look: white features on a black face. Painting the
    // backdrop here makes the face independent of the active xiaozhi theme.
    lv_obj_set_style_bg_color(root_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(root_, 0, 0);
    lv_obj_set_style_border_width(root_, 0, 0);
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    // xiaozhi's container is a column flex layout. Without this flag the 480x480
    // face would be laid out as a flex item and push the status bar and chat
    // area off screen.
    lv_obj_add_flag(root_, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_move_to_index(root_, 0);  // behind chat bubbles / status bar

    cur_ = FaceState();
    tgt_ = FaceState();

    const int blur_d = (int)(64 * scale_);
    blush_l_ = MakeBox(root_, blur_d, blur_d, kColBlush, (lv_opa_t)cur_.blush, blur_d / 2);
    blush_r_ = MakeBox(root_, blur_d, blur_d, kColBlush, (lv_opa_t)cur_.blush, blur_d / 2);
    // Second, brighter layer + a little shine slash give the cheeks a soft
    // anime "glow" instead of one flat disc.
    const int blur_in = std::max(8, blur_d - (int)(20 * scale_));
    blush2_l_ = MakeBox(root_, blur_in, blur_in, kColBlushIn, (lv_opa_t)cur_.blush, blur_in / 2);
    blush2_r_ = MakeBox(root_, blur_in, blur_in, kColBlushIn, (lv_opa_t)cur_.blush, blur_in / 2);
    blush_hi_l_ = MakeLine(root_, kColBlushHi, std::max(2, (int)(4 * scale_)));
    blush_hi_r_ = MakeLine(root_, kColBlushHi, std::max(2, (int)(4 * scale_)));
    blush_hi2_l_ = MakeLine(root_, kColBlushHi, std::max(2, (int)(4 * scale_)));
    blush_hi2_r_ = MakeLine(root_, kColBlushHi, std::max(2, (int)(4 * scale_)));

    const int ew = (int)(cur_.eye_w * scale_);
    const int eh = (int)(cur_.eye_h * scale_);

    eye_l_ = MakeBox(root_, ew, eh, kColFace, LV_OPA_COVER, std::min(ew, eh) / 2);
    eye_r_ = MakeBox(root_, ew, eh, kColFace, LV_OPA_COVER, std::min(ew, eh) / 2);
    // soft glossy gradient: pure white on top -> rosy white at the bottom
    lv_obj_set_style_bg_grad_color(eye_l_, lv_color_hex(kColEyeBot), 0);
    lv_obj_set_style_bg_grad_dir(eye_l_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_grad_color(eye_r_, lv_color_hex(kColEyeBot), 0);
    lv_obj_set_style_bg_grad_dir(eye_r_, LV_GRAD_DIR_VER, 0);

    const int pd = (int)(cur_.pupil_d * scale_);
    pupil_l_ = MakeBox(eye_l_, pd, pd, kColPupil, LV_OPA_COVER, 999);
    pupil_r_ = MakeBox(eye_r_, pd, pd, kColPupil, LV_OPA_COVER, 999);
    // deep plum gradient so the iris has depth instead of a flat black disc
    lv_obj_set_style_bg_grad_color(pupil_l_, lv_color_hex(kColPupilBot), 0);
    lv_obj_set_style_bg_grad_dir(pupil_l_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_grad_color(pupil_r_, lv_color_hex(kColPupilBot), 0);
    lv_obj_set_style_bg_grad_dir(pupil_r_, LV_GRAD_DIR_VER, 0);

    // Specular highlight, drawn as a child of the pupil so it tracks the gaze.
    const int gd = std::max(5, (int)(pd * 0.30f));
    glint_l_ = MakeBox(pupil_l_, gd, gd, kColGlint, LV_OPA_COVER, 999);
    glint_r_ = MakeBox(pupil_r_, gd, gd, kColGlint, LV_OPA_COVER, 999);
    lv_obj_set_pos(glint_l_, (int)(pd * 0.54f), (int)(pd * 0.10f));
    lv_obj_set_pos(glint_r_, (int)(pd * 0.54f), (int)(pd * 0.10f));
    // Small secondary sparkle in the lower-left of the pupil: big anime eyes.
    const int gs = std::max(3, (int)(pd * 0.14f));
    glint_s_l_ = MakeBox(pupil_l_, gs, gs, kColGlint, LV_OPA_COVER, 999);
    glint_s_r_ = MakeBox(pupil_r_, gs, gs, kColGlint, LV_OPA_COVER, 999);
    lv_obj_set_pos(glint_s_l_, (int)(pd * 0.21f), (int)(pd * 0.69f));
    lv_obj_set_pos(glint_s_r_, (int)(pd * 0.21f), (int)(pd * 0.69f));
    // Tiny third sparkle near the right edge of the pupil, slightly translucent.
    const int gt = std::max(2, (int)(pd * 0.08f));
    glint_t_l_ = MakeBox(pupil_l_, gt, gt, kColGlint, (lv_opa_t)200, 999);
    glint_t_r_ = MakeBox(pupil_r_, gt, gt, kColGlint, (lv_opa_t)200, 999);
    lv_obj_set_pos(glint_t_l_, (int)(pd * 0.80f), (int)(pd * 0.42f));
    lv_obj_set_pos(glint_t_r_, (int)(pd * 0.80f), (int)(pd * 0.42f));

    alt_l_ = MakeLine(root_, kColFace, (int)(19 * scale_));
    alt_r_ = MakeLine(root_, kColFace, (int)(19 * scale_));
    lv_obj_add_flag(alt_l_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(alt_r_, LV_OBJ_FLAG_HIDDEN);

    // Pink tongue: lives behind the lips, revealed only while the mouth is open.
    tongue_ = MakeBox(root_, 20, 12, kColTongueTop, LV_OPA_COVER, 999);
    lv_obj_set_style_bg_grad_color(tongue_, lv_color_hex(kColTongueBot), 0);
    lv_obj_set_style_bg_grad_dir(tongue_, LV_GRAD_DIR_VER, 0);
    lv_obj_add_flag(tongue_, LV_OBJ_FLAG_HIDDEN);

    mouth_top_ = MakeLine(root_, kColFace, (int)(12 * scale_));
    mouth_bot_ = MakeLine(root_, kColFace, (int)(12 * scale_));

    // tiny soft nose dot
    const int nose_d = std::max(4, (int)(7 * scale_));
    nose_ = MakeBox(root_, nose_d, nose_d, kColNose, (lv_opa_t)210, nose_d / 2);

    brow_l_ = MakeLine(root_, kColFace, (int)(9 * scale_));
    brow_r_ = MakeLine(root_, kColFace, (int)(9 * scale_));

    // girly extras: bold upper lash arc, thin eyelid crease, and three slender
    // fanned outer-corner lashes per eye
    const int lash_w = std::max(6, (int)(13 * scale_));
    lash_l_ = MakeLine(root_, kColFace, lash_w);
    lash_r_ = MakeLine(root_, kColFace, lash_w);
    const int crease_w = std::max(3, (int)(5 * scale_));
    crease_l_ = MakeLine(root_, kColFace, crease_w);
    crease_r_ = MakeLine(root_, kColFace, crease_w);
    lv_obj_set_style_line_opa(crease_l_, (lv_opa_t)205, 0);
    lv_obj_set_style_line_opa(crease_r_, (lv_opa_t)205, 0);
    flick1_l_ = MakeLine(root_, kColFace, std::max(5, (int)(8 * scale_)));
    flick1_r_ = MakeLine(root_, kColFace, std::max(5, (int)(8 * scale_)));
    flick2_l_ = MakeLine(root_, kColFace, std::max(5, (int)(9 * scale_)));
    flick2_r_ = MakeLine(root_, kColFace, std::max(5, (int)(9 * scale_)));
    flick3_l_ = MakeLine(root_, kColFace, std::max(5, (int)(8 * scale_)));
    flick3_r_ = MakeLine(root_, kColFace, std::max(5, (int)(8 * scale_)));

    SetEmotion("neutral");
    cur_ = tgt_;
    Apply(cur_, 1.0f, 1.0f);

#if STACKCHAN_FACE_DIAG
    // Bright green dot in the top-left corner: if it shows up on the panel the
    // render path and layer order are fine and only the geometry is in question.
    lv_obj_t* dot = MakeBox(root_, 24, 24, 0x00FF00, LV_OPA_COVER, 12);
    lv_obj_set_pos(dot, 8, 8);
#endif

    {
        lv_area_t c;
        lv_obj_get_coords(root_, &c);
        ESP_LOGI(kTag, "face root coords %d,%d -> %d,%d visible=%d hidden=%d children=%u", (int)c.x1,
                 (int)c.y1, (int)c.x2, (int)c.y2, (int)lv_obj_is_visible(root_),
                 (int)lv_obj_has_flag(root_, LV_OBJ_FLAG_HIDDEN),
                 (unsigned)lv_obj_get_child_cnt(root_));
    }

    last_tick_ms_ = (int)lv_tick_get();
    timer_ = lv_timer_create(
        [](lv_timer_t* t) { static_cast<StackChanFace*>(lv_timer_get_user_data(t))->Tick(); },
        40, this);
    a_period_ = 40;

    ESP_LOGI(kTag, "StackChan face v2 created (%dx%d)", w_, h_);
}

// ---------------------------------------------------------------------------
// emotion table
// ---------------------------------------------------------------------------

void StackChanFace::SetEmotion(const char* emotion) { SetTarget(emotion); }

void StackChanFace::SetTarget(const char* emotion) {
    if (root_ == nullptr) {
        return;
    }

    FaceState s;  // neutral defaults

    if (emotion == nullptr) {
        emotion = "neutral";
    }

    // Exact names first, then a loose keyword fallback: xiaozhi occasionally
    // emits emotion names outside the documented 21 (e.g. "robot_2").
    if (!strcmp(emotion, "neutral")) {
        // defaults
    } else if (!strcmp(emotion, "happy")) {
        s.eye_h = 78; s.brow_l_dy = -8; s.brow_r_dy = -8;
        s.mouth_curve = 0.95f; s.mouth_w = 132; s.blush = 90;
        s.eye_alt = 1; s.eye_alt_amt = 1.0f;
    } else if (!strcmp(emotion, "laughing")) {
        s.eye_h = 76;
        s.brow_l_dy = -10; s.brow_r_dy = -10;
        s.mouth_curve = 0.75f; s.mouth_w = 118; s.mouth_open = 0.5f; s.blush = 130;
        s.eye_alt = 1; s.eye_alt_amt = 1.0f;
    } else if (!strcmp(emotion, "funny")) {
        s.eye_h = 92; s.pupil_dy = -10; s.brow_l_dy = -12; s.brow_r_dy = 4;
        s.mouth_curve = 0.6f; s.mouth_w = 124; s.mouth_open = 0.12f; s.blush = 80;
    } else if (!strcmp(emotion, "sad")) {
        s.eye_h = 98; s.pupil_dy = 10; s.brow_tilt = -13;
        s.mouth_curve = -0.9f; s.mouth_w = 112; s.blush = 15;
    } else if (!strcmp(emotion, "angry")) {
        s.eye_h = 84; s.brow_tilt = 17; s.brow_l_dy = 6; s.brow_r_dy = 6;
        s.mouth_curve = -0.5f; s.mouth_w = 108; s.blush = 70;
        s.eye_alt = 2; s.eye_alt_amt = 0.95f;
    } else if (!strcmp(emotion, "crying")) {
        s.eye_h = 68; s.pupil_dy = 10; s.brow_tilt = -14;
        s.mouth_curve = -1.0f; s.mouth_w = 92; s.mouth_open = 0.25f; s.blush = 45;
    } else if (!strcmp(emotion, "loving")) {
        s.eye_h = 62; s.brow_l_dy = -6; s.brow_r_dy = -6;
        s.mouth_curve = 1.0f; s.mouth_w = 118; s.mouth_open = 0.08f; s.blush = 200;
        s.eye_alt = 1; s.eye_alt_amt = 1.0f;
    } else if (!strcmp(emotion, "embarrassed")) {
        s.eye_h = 72; s.pupil_dx = 12; s.brow_l_dy = -4; s.brow_r_dy = -4;
        s.mouth_curve = 0.35f; s.mouth_w = 96; s.blush = 235;
    } else if (!strcmp(emotion, "surprised")) {
        s.eye_w = 96; s.eye_h = 118; s.pupil_d = 26;
        s.brow_l_dy = -18; s.brow_r_dy = -18;
        s.mouth_w = 74; s.mouth_open = 0.42f; s.blush = 30;
    } else if (!strcmp(emotion, "shocked")) {
        s.eye_w = 100; s.eye_h = 126; s.pupil_d = 22;
        s.brow_l_dy = -22; s.brow_r_dy = -22;
        s.mouth_w = 92; s.mouth_open = 0.6f; s.blush = 20;
    } else if (!strcmp(emotion, "thinking")) {
        s.eye_h = 94; s.pupil_dx = 14; s.pupil_dy = -10;
        s.brow_l_dy = -12; s.brow_r_dy = 6;
        s.mouth_w = 100; s.mouth_curve = -0.2f; s.blush = 30;
    } else if (!strcmp(emotion, "winking")) {
        s.eye_h = 100; s.wink = 1.0f;
        s.mouth_curve = 0.8f; s.mouth_w = 126; s.blush = 110;
    } else if (!strcmp(emotion, "cool")) {
        s.eye_h = 58; s.brow_tilt = 10; s.brow_l_dy = 8; s.brow_r_dy = 8;
        s.mouth_curve = -0.15f; s.mouth_w = 106; s.blush = 25;
    } else if (!strcmp(emotion, "relaxed")) {
        s.eye_h = 56; s.mouth_curve = 0.55f; s.mouth_w = 118; s.blush = 60;
        s.eye_alt = 1; s.eye_alt_amt = 0.85f;
    } else if (!strcmp(emotion, "delicious")) {
        s.eye_h = 68; s.mouth_curve = 0.85f; s.mouth_w = 116; s.mouth_open = 0.2f; s.blush = 110;
        s.eye_alt = 1; s.eye_alt_amt = 0.7f;
    } else if (!strcmp(emotion, "kissy")) {
        s.eye_h = 66; s.mouth_w = 58; s.mouth_open = 0.2f; s.mouth_curve = 0.2f; s.blush = 130;
    } else if (!strcmp(emotion, "confident")) {
        s.eye_h = 74; s.brow_tilt = -8; s.brow_l_dy = -4; s.brow_r_dy = -4;
        s.mouth_curve = 0.5f; s.mouth_w = 124; s.blush = 50;
    } else if (!strcmp(emotion, "sleepy")) {
        s.eye_h = 16; s.brow_opa = 0; s.mouth_w = 74; s.mouth_open = 0.12f;
        s.mouth_curve = -0.2f; s.blush = 40;
    } else if (!strcmp(emotion, "silly")) {
        s.eye_h = 88; s.pupil_dx = -14; s.brow_l_dy = -10; s.brow_r_dy = 10;
        s.mouth_curve = 0.6f; s.mouth_w = 140; s.mouth_open = 0.3f; s.blush = 90;
    } else if (!strcmp(emotion, "confused")) {
        s.eye_h = 96; s.pupil_dx = 14; s.brow_l_dy = -14; s.brow_r_dy = 8;
        s.mouth_curve = -0.35f; s.mouth_w = 100; s.blush = 30;
    } else if (strstr(emotion, "happy") || strstr(emotion, "joy")) {
        s.eye_h = 78; s.mouth_curve = 0.95f; s.mouth_w = 132; s.blush = 90;
        s.eye_alt = 1; s.eye_alt_amt = 1.0f;
    } else if (strstr(emotion, "sad") || strstr(emotion, "cry")) {
        s.eye_h = 96; s.brow_tilt = -13; s.mouth_curve = -0.85f; s.mouth_w = 108;
    } else if (strstr(emotion, "angry") || strstr(emotion, "mad")) {
        s.eye_h = 84; s.brow_tilt = 17; s.mouth_curve = -0.5f; s.mouth_w = 108;
        s.eye_alt = 2; s.eye_alt_amt = 0.9f;
    } else if (strstr(emotion, "surp") || strstr(emotion, "shock")) {
        s.eye_w = 98; s.eye_h = 122; s.pupil_d = 24;
        s.brow_l_dy = -20; s.brow_r_dy = -20;
        s.mouth_w = 84; s.mouth_open = 0.5f;
    } else if (strstr(emotion, "think")) {
        s.eye_h = 94; s.pupil_dx = 14; s.pupil_dy = -10;
        s.brow_l_dy = -12; s.brow_r_dy = 6; s.mouth_curve = -0.2f; s.mouth_w = 100;
    } else if (!strcmp(emotion, "neutral")) {
        // handled above
    } else {
        ESP_LOGD(kTag, "unknown emotion '%s' -> neutral", emotion);
    }

    base_mouth_open_ = s.mouth_open;

    // A translucent pink blended onto a black face reads far darker than the
    // same value on white, so lift every emotion's blush into the visible range.
    s.blush = Clampf(s.blush * 1.25f + 12.0f, 0.0f, 255.0f);

    // Girl-style face: a smaller mouth across every emotion (cute proportions).
    s.mouth_w *= 0.80f;

    // Switching between alternate eye shapes would visibly morph unless the old
    // shape has faded out first, so restart the cross-fade from zero.
    if (s.eye_alt != tgt_.eye_alt) {
        cur_.eye_alt_amt = 0.0f;
        cur_.eye_alt = s.eye_alt;
    }

    tgt_ = s;
    ESP_LOGI(kTag, "emotion -> %s", emotion);
}

void StackChanFace::Poke() { poke_ = 1.0f; }

void StackChanFace::NotifyMotion(float strength) {
    motion_ = Clampf(strength, 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------
// alternate eye shapes (^ ^ and > <)
// ---------------------------------------------------------------------------

void StackChanFace::UpdateEyeAlt(int kind, int ew) {
    const float sc = scale_;
    const int cx = w_ / 2;
    const int eye_cy = (int)lroundf(180 * sc);
    const int eye_dx = (int)lroundf(106 * sc);
    const float half = ew * 0.5f;

    const int key = kind * 100000 + ew;
    if (key == a_alt_key_) {
        return;
    }
    a_alt_key_ = key;
    a_alt_kind_ = kind;

    if (kind == 2) {
        // ">" on the left, "<" on the right.
        alt_pts_l_[0].x = cx - eye_dx - half * 0.52f;
        alt_pts_l_[0].y = eye_cy - half * 0.50f;
        alt_pts_l_[1].x = cx - eye_dx + half * 0.62f;
        alt_pts_l_[1].y = eye_cy;
        alt_pts_l_[2].x = cx - eye_dx - half * 0.52f;
        alt_pts_l_[2].y = eye_cy + half * 0.50f;

        alt_pts_r_[0].x = cx + eye_dx + half * 0.52f;
        alt_pts_r_[0].y = eye_cy - half * 0.50f;
        alt_pts_r_[1].x = cx + eye_dx - half * 0.62f;
        alt_pts_r_[1].y = eye_cy;
        alt_pts_r_[2].x = cx + eye_dx + half * 0.52f;
        alt_pts_r_[2].y = eye_cy + half * 0.50f;

        lv_line_set_points(alt_l_, alt_pts_l_, 3);
        lv_line_set_points(alt_r_, alt_pts_r_, 3);
        return;
    }

    // "^" happy arc: ends on the eye centre line, apex ~0.62 half above it.
    for (int i = 0; i < 9; i++) {
        const float t = (float)i / 8.0f;
        const float x = (t * 2.0f - 1.0f) * half;
        const float y = -sinf(t * 3.14159265f) * half * 0.62f;
        alt_pts_l_[i].x = (float)(cx - eye_dx) + x;
        alt_pts_l_[i].y = (float)eye_cy + y;
        alt_pts_r_[i].x = (float)(cx + eye_dx) + x;
        alt_pts_r_[i].y = (float)eye_cy + y;
    }
    lv_line_set_points(alt_l_, alt_pts_l_, 9);
    lv_line_set_points(alt_r_, alt_pts_r_, 9);
}

// ---------------------------------------------------------------------------
// per-frame apply
// ---------------------------------------------------------------------------

void StackChanFace::Apply(const FaceState& st, float blink_l, float blink_r) {
    const float sc = scale_;
    const int cx = w_ / 2;

    const int ew = Clampi((int)lroundf(st.eye_w * sc), 24, 240);
    const int eye_dx = (int)lroundf(106 * sc);
    const int eye_cy = (int)lroundf(180 * sc) + (int)lroundf(st.body_dy * sc);

    int eh_l = Clampi((int)lroundf(st.eye_h * sc * blink_l), 7, 320);
    int eh_r = Clampi((int)lroundf(st.eye_h * sc * blink_r), 7, 320);

    const int amt = Clampi((int)lroundf(Clampf(st.eye_alt_amt, 0.0f, 1.0f) * 255.0f), 0, 255);
    const int eye_opa = 255 - amt;

    // ---- capsule eyes -----------------------------------------------------
    const int r_l = std::min(ew, eh_l) / 2;
    const int r_r = std::min(ew, eh_r) / 2;
    const bool ew_changed = (ew != a_ew_);
    const bool eopa_changed = (eye_opa != a_eopa_);

    if (ew_changed || eh_l != a_eh_l_ || r_l != a_er_l_ || eopa_changed ||
        eye_cy != a_eye_dy_) {
        lv_obj_set_size(eye_l_, ew, eh_l);
        if (r_l != a_er_l_) {
            lv_obj_set_style_radius(eye_l_, r_l, 0);
        }
        if (eopa_changed) {
            lv_obj_set_style_bg_opa(eye_l_, (lv_opa_t)eye_opa, 0);
        }
        lv_obj_set_pos(eye_l_, cx - eye_dx - ew / 2, eye_cy - eh_l / 2);
        a_eh_l_ = eh_l;
        a_er_l_ = r_l;
    }
    if (ew_changed || eh_r != a_eh_r_ || r_r != a_er_r_ || eopa_changed ||
        eye_cy != a_eye_dy_) {
        lv_obj_set_size(eye_r_, ew, eh_r);
        if (r_r != a_er_r_) {
            lv_obj_set_style_radius(eye_r_, r_r, 0);
        }
        if (eopa_changed) {
            lv_obj_set_style_bg_opa(eye_r_, (lv_opa_t)eye_opa, 0);
        }
        lv_obj_set_pos(eye_r_, cx + eye_dx - ew / 2, eye_cy - eh_r / 2);
        a_eh_r_ = eh_r;
        a_er_r_ = r_r;
    }
    if (ew_changed) {
        a_ew_ = ew;
    }
    if (eopa_changed) {
        a_eopa_ = eye_opa;
    }
    if (eye_cy != a_eye_dy_) {
        a_eye_dy_ = eye_cy;
    }

    // ---- alternate eye shape ---------------------------------------------
    if (amt > 0 && st.eye_alt > 0) {
        UpdateEyeAlt(st.eye_alt, ew);
        lv_obj_remove_flag(alt_l_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(alt_r_, LV_OBJ_FLAG_HIDDEN);
    } else if (a_alt_opa_ != 0 || st.eye_alt <= 0) {
        lv_obj_add_flag(alt_l_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(alt_r_, LV_OBJ_FLAG_HIDDEN);
    }
    if (amt != a_alt_opa_) {
        lv_obj_set_style_line_opa(alt_l_, (lv_opa_t)amt, 0);
        lv_obj_set_style_line_opa(alt_r_, (lv_opa_t)amt, 0);
        a_alt_opa_ = amt;
    }

    // ---- eyelashes: bold upper lash arc + crease + three fanned lashes -----
    // All tied to the live eye height, so they squash with a blink and
    // disappear together with the capsule eye when a ^ ^ / > < shape fades in.
    if (ew != a_lash_ew_ || eh_l != a_lash_ehl_ || eh_r != a_lash_ehr_ || eye_cy != a_lash_cy_) {
        const float rw = (float)ew * 0.5f;
        const float rh_l = (float)eh_l * 0.5f;
        const float rh_r = (float)eh_r * 0.5f;
        auto build_lash = [&](lv_point_precise_t* pts, int ex, float rh) {
            for (int i = 0; i < 11; i++) {
                const float t = -0.84f + 1.68f * i / 10.0f;
                const float u = t * (rw + 1.0f);
                const float yy = (float)eye_cy - (rh + 3.0f) * sqrtf(std::max(0.0f, 1.0f - t * t));
                pts[i].x = (float)ex + u;
                pts[i].y = yy;
            }
        };
        auto build_crease = [&](lv_point_precise_t* pts, int ex, float rh) {
            for (int i = 0; i < 9; i++) {
                const float t = -0.50f + 1.00f * i / 8.0f;
                const float u = t * (rw + 1.0f);
                const float yy = (float)eye_cy - (rh + 15.0f) * sqrtf(std::max(0.0f, 1.0f - t * t));
                pts[i].x = (float)ex + u;
                pts[i].y = yy;
            }
        };
        // One slender outer lash: starts on the lash arc, curves up and out.
        auto build_flick = [&](lv_point_precise_t* pts, int ex, float rh, int outer, float t,
                               float len, float deg) {
            const float u = t * (rw + 1.0f);
            const float by_ = (float)eye_cy - (rh + 3.0f) * sqrtf(std::max(0.0f, 1.0f - t * t));
            const float bx_ = (float)ex + (float)outer * (u - 2.0f);
            const float by2 = by_ + 5.0f;
            const float ang = deg * 3.14159265f / 180.0f;
            pts[0].x = bx_;
            pts[0].y = by2;
            pts[1].x = bx_ + (float)outer * len * 0.55f * cosf(ang);
            pts[1].y = by2 - len * 0.55f * sinf(ang) - 1.5f;
            pts[2].x = bx_ + (float)outer * len * cosf(ang);
            pts[2].y = by2 - len * sinf(ang) - 5.0f;
        };
        build_lash(lash_l_pts_, cx - eye_dx, rh_l);
        build_lash(lash_r_pts_, cx + eye_dx, rh_r);
        build_crease(crease_l_pts_, cx - eye_dx, rh_l);
        build_crease(crease_r_pts_, cx + eye_dx, rh_r);
        build_flick(flick1_l_pts_, cx - eye_dx, rh_l, -1, 0.95f, 26.0f, 56.0f);
        build_flick(flick1_r_pts_, cx + eye_dx, rh_r, +1, 0.95f, 26.0f, 56.0f);
        build_flick(flick2_l_pts_, cx - eye_dx, rh_l, -1, 0.82f, 32.0f, 36.0f);
        build_flick(flick2_r_pts_, cx + eye_dx, rh_r, +1, 0.82f, 32.0f, 36.0f);
        build_flick(flick3_l_pts_, cx - eye_dx, rh_l, -1, 0.66f, 26.0f, 16.0f);
        build_flick(flick3_r_pts_, cx + eye_dx, rh_r, +1, 0.66f, 26.0f, 16.0f);
        lv_line_set_points(lash_l_, lash_l_pts_, 11);
        lv_line_set_points(lash_r_, lash_r_pts_, 11);
        lv_line_set_points(crease_l_, crease_l_pts_, 9);
        lv_line_set_points(crease_r_, crease_r_pts_, 9);
        lv_line_set_points(flick1_l_, flick1_l_pts_, 3);
        lv_line_set_points(flick1_r_, flick1_r_pts_, 3);
        lv_line_set_points(flick2_l_, flick2_l_pts_, 3);
        lv_line_set_points(flick2_r_, flick2_r_pts_, 3);
        lv_line_set_points(flick3_l_, flick3_l_pts_, 3);
        lv_line_set_points(flick3_r_, flick3_r_pts_, 3);
        a_lash_ew_ = ew;
        a_lash_ehl_ = eh_l;
        a_lash_ehr_ = eh_r;
        a_lash_cy_ = eye_cy;
    }
    if (eye_opa != a_lash_opa_) {
        lv_obj_t* lash_objs[] = {lash_l_,       lash_r_,       crease_l_,   crease_r_,
                                 flick1_l_,     flick1_r_,     flick2_l_,   flick2_r_,
                                 flick3_l_,     flick3_r_};
        lv_opa_t crease_opa = (lv_opa_t)(205 * eye_opa / 255);
        for (lv_obj_t* o : lash_objs) {
            lv_obj_set_style_line_opa(o, eye_opa, 0);
        }
        lv_obj_set_style_line_opa(crease_l_, crease_opa, 0);
        lv_obj_set_style_line_opa(crease_r_, crease_opa, 0);
        const bool hide = (eye_opa == 0);
        for (lv_obj_t* o : lash_objs) {
            if (hide) {
                lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            }
        }
        a_lash_opa_ = eye_opa;
    }

    // ---- pupils + glint ---------------------------------------------------
    const int pd = Clampi((int)lroundf(st.pupil_d * sc), 4, 200);

    if (pd != a_pd_) {
        lv_obj_set_size(pupil_l_, pd, pd);
        lv_obj_set_size(pupil_r_, pd, pd);
        const int gd = std::max(5, (int)(pd * 0.30f));
        lv_obj_set_size(glint_l_, gd, gd);
        lv_obj_set_size(glint_r_, gd, gd);
        lv_obj_set_pos(glint_l_, (int)(pd * 0.54f), (int)(pd * 0.10f));
        lv_obj_set_pos(glint_r_, (int)(pd * 0.54f), (int)(pd * 0.10f));
        const int gs = std::max(3, (int)(pd * 0.14f));
        lv_obj_set_size(glint_s_l_, gs, gs);
        lv_obj_set_size(glint_s_r_, gs, gs);
        lv_obj_set_pos(glint_s_l_, (int)(pd * 0.21f), (int)(pd * 0.69f));
        lv_obj_set_pos(glint_s_r_, (int)(pd * 0.21f), (int)(pd * 0.69f));
        const int gt = std::max(2, (int)(pd * 0.08f));
        lv_obj_set_size(glint_t_l_, gt, gt);
        lv_obj_set_size(glint_t_r_, gt, gt);
        lv_obj_set_pos(glint_t_l_, (int)(pd * 0.80f), (int)(pd * 0.42f));
        lv_obj_set_pos(glint_t_r_, (int)(pd * 0.80f), (int)(pd * 0.42f));
        a_pd_ = pd;
    }

    const int pupil_opa = Clampi((int)(255.0f * (1.0f - Clampf(st.eye_alt_amt * 1.35f, 0.0f, 1.0f))),
                                 0, 255);
    if (pupil_opa != a_popa_) {
        lv_obj_set_style_bg_opa(pupil_l_, (lv_opa_t)pupil_opa, 0);
        lv_obj_set_style_bg_opa(pupil_r_, (lv_opa_t)pupil_opa, 0);
        a_popa_ = pupil_opa;
    }

    const int max_dx = std::max(0, (ew - pd) / 2 - 2);
    const int max_dy_l = std::max(0, (eh_l - pd) / 2 - 2);
    const int max_dy_r = std::max(0, (eh_r - pd) / 2 - 2);
    const int conv = (int)lroundf(st.converge * sc);
    const int gdx = (int)lroundf(st.pupil_dx * sc);
    const int gdy = (int)lroundf(st.pupil_dy * sc);

    const int pdx_l = Clampi(gdx + conv, -max_dx, max_dx);
    const int pdx_r = Clampi(gdx - conv, -max_dx, max_dx);
    const int pdy_l = Clampi(gdy, -max_dy_l, max_dy_l);
    const int pdy_r = Clampi(gdy, -max_dy_r, max_dy_r);

    if (eh_l < pd + 10 || pupil_opa == 0) {
        lv_obj_add_flag(pupil_l_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(pupil_l_, LV_OBJ_FLAG_HIDDEN);
        if (pdx_l != a_pdx_l_ || pdy_l != a_pdy_l_) {
            lv_obj_set_pos(pupil_l_, (ew - pd) / 2 + pdx_l, (eh_l - pd) / 2 + pdy_l);
            a_pdx_l_ = pdx_l;
            a_pdy_l_ = pdy_l;
        }
    }
    if (eh_r < pd + 10 || pupil_opa == 0) {
        lv_obj_add_flag(pupil_r_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(pupil_r_, LV_OBJ_FLAG_HIDDEN);
        if (pdx_r != a_pdx_r_ || pdy_r != a_pdy_r_) {
            lv_obj_set_pos(pupil_r_, (ew - pd) / 2 + pdx_r, (eh_r - pd) / 2 + pdy_r);
            a_pdx_r_ = pdx_r;
            a_pdy_r_ = pdy_r;
        }
    }

    // ---- blush (two-layer soft glow + shine slash) -------------------------
    const int bopa = Clampi((int)lroundf(st.blush), 0, 255);
    const int bd = (int)((52 + 30 * (bopa / 255.0f)) * sc);
    const int bd_in = std::max(8, bd - (int)(20 * sc));
    const int bopa_out = Clampi((int)(bopa * 0.95f), 0, 255);
    const int bopa_in = Clampi((int)(bopa * 1.50f), 0, 255);
    const int bopa_hi = Clampi((int)(bopa * 1.60f), 0, 255);
    if (bopa_out != a_blush_opa_) {
        lv_obj_set_style_bg_opa(blush_l_, (lv_opa_t)bopa_out, 0);
        lv_obj_set_style_bg_opa(blush_r_, (lv_opa_t)bopa_out, 0);
        a_blush_opa_ = bopa_out;
    }
    if (bopa_in != a_blush2_opa_) {
        lv_obj_set_style_bg_opa(blush2_l_, (lv_opa_t)bopa_in, 0);
        lv_obj_set_style_bg_opa(blush2_r_, (lv_opa_t)bopa_in, 0);
        a_blush2_opa_ = bopa_in;
    }
    if (bopa_hi != a_blush_hi_opa_) {
        lv_obj_set_style_line_opa(blush_hi_l_, (lv_opa_t)bopa_hi, 0);
        lv_obj_set_style_line_opa(blush_hi_r_, (lv_opa_t)bopa_hi, 0);
        lv_obj_set_style_line_opa(blush_hi2_l_, (lv_opa_t)bopa_hi, 0);
        lv_obj_set_style_line_opa(blush_hi2_r_, (lv_opa_t)bopa_hi, 0);
        a_blush_hi_opa_ = bopa_hi;
    }
    if (bd != a_blush_d_ || bd_in != a_blush_in_d_ || eye_cy != a_blush_dy_) {
        lv_obj_set_size(blush_l_, bd, bd);
        lv_obj_set_size(blush_r_, bd, bd);
        lv_obj_set_size(blush2_l_, bd_in, bd_in);
        lv_obj_set_size(blush2_r_, bd_in, bd_in);
        const int bx = (int)lroundf(160 * sc);
        const int by = (int)lroundf(250 * sc) + (int)lroundf(st.body_dy * sc);
        lv_obj_set_pos(blush_l_, cx - bx - bd / 2, by - bd / 2);
        lv_obj_set_pos(blush_r_, cx + bx - bd / 2, by - bd / 2);
        lv_obj_set_pos(blush2_l_, cx - bx - bd_in / 2, by - bd_in / 2);
        lv_obj_set_pos(blush2_r_, cx + bx - bd_in / 2, by - bd_in / 2);
        // two parallel shine slashes "//" per cheek
        const float sdx = 4.0f * sc;
        const float sdy = 8.0f * sc;
        const float gap_x = 6.0f * sc;
        auto set_slash = [&](lv_point_precise_t* pts, int ccx, int cy, float off) {
            pts[0].x = (float)ccx + off - sdx;
            pts[0].y = (float)cy + sdy;
            pts[1].x = (float)ccx + off + sdx;
            pts[1].y = (float)cy - sdy;
        };
        set_slash(blush_hi_l_pts_, cx - bx, by, -gap_x);
        set_slash(blush_hi_r_pts_, cx + bx, by, -gap_x);
        set_slash(blush_hi2_l_pts_, cx - bx, by, +gap_x);
        set_slash(blush_hi2_r_pts_, cx + bx, by, +gap_x);
        lv_line_set_points(blush_hi_l_, blush_hi_l_pts_, 2);
        lv_line_set_points(blush_hi_r_, blush_hi_r_pts_, 2);
        lv_line_set_points(blush_hi2_l_, blush_hi2_l_pts_, 2);
        lv_line_set_points(blush_hi2_r_, blush_hi2_r_pts_, 2);
        a_blush_d_ = bd;
        a_blush_in_d_ = bd_in;
        a_blush_dy_ = eye_cy;
    }

    // ---- tiny nose dot ----------------------------------------------------
    {
        const int nd = (int)lroundf(7 * sc);
        const int ny = (int)lroundf(276 * sc) + (int)lroundf(st.body_dy * sc);
        lv_obj_set_pos(nose_, cx - nd / 2, ny - nd / 2);
    }

    // ---- mouth: two lips with the backdrop showing between them -----------
    const int mcy = (int)lroundf(306 * sc) + (int)lroundf(st.body_dy * sc);
    const float open = Clampf(st.mouth_open, 0.0f, 1.0f);
    // Opening the mouth also narrows it and bows both lips outward, so an "ahh"
    // reads as a round mouth instead of two parallel bars.
    const int mw = Clampi((int)lroundf(st.mouth_w * (1.0f - 0.28f * open) * sc), 20, 320);
    const int gap = (int)lroundf(open * 56 * sc);
    const float curve = st.mouth_curve;
    const int up_amp = (int)lroundf((curve * 24.0f - open * 30.0f) * sc);
    const int lo_amp = (int)lroundf((curve * 24.0f + open * 36.0f) * sc);

    const int mouth_key = mw * 1000000 + gap * 1000 + (Clampi(up_amp, -200, 200) + 200) * 3 +
                          (Clampi(lo_amp, -200, 200) + 200);
    if (mouth_key != a_mouth_key_ || mcy != a_mouth_dy_) {
        const int n = 15;
        const int top_y = mcy - (int)(gap * 0.35f);
        const int bot_y = mcy + (int)(gap * 0.65f);
        for (int i = 0; i < n; i++) {
            const float t = (float)i / (float)(n - 1);
            const float k = 1.0f - (2.0f * t - 1.0f) * (2.0f * t - 1.0f);  // 0..1..0
            const float x = (float)(cx - mw / 2) + t * (float)mw;
            mouth_top_pts_[i].x = x;
            mouth_top_pts_[i].y = (float)top_y + up_amp * k;
            mouth_bot_pts_[i].x = x;
            mouth_bot_pts_[i].y = (float)bot_y + lo_amp * k;
        }
        lv_line_set_points(mouth_top_, mouth_top_pts_, n);
        lv_line_set_points(mouth_bot_, mouth_bot_pts_, n);
        // tongue peeks through the gap once the mouth is clearly open
        if (gap >= 8) {
            const int tw = std::max(10, (int)lroundf(mw * 0.55f));
            const int th = std::max(6, (int)lroundf(gap * 0.95f));
            lv_obj_set_size(tongue_, tw, th);
            lv_obj_set_pos(tongue_, cx - tw / 2, bot_y + (int)lroundf(2 * sc) - th / 2);
            lv_obj_remove_flag(tongue_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(tongue_, LV_OBJ_FLAG_HIDDEN);
        }
        a_mouth_key_ = mouth_key;
        a_mouth_dy_ = mcy;
    }

    // ---- brows: thin, softly arched ---------------------------------------
    const int by = (int)lroundf(98 * sc) + (int)lroundf(st.body_dy * sc);
    const int bx = eye_dx;
    const int half = (int)lroundf(40 * sc);
    const float tilt = st.brow_tilt * sc;
    const float arch = 8.0f * sc;

    for (int i = 0; i < 9; i++) {
        const float u = -1.0f + 0.25f * i;  // -1 outer .. +1 inner (left brow)
        const float arch_y = arch * (1.0f - u * u);
        brow_l_pts_[i].x = (float)(cx - bx) + u * (float)half;
        brow_l_pts_[i].y = (float)by + tilt * u - arch_y + st.brow_l_dy * sc;
        brow_r_pts_[i].x = (float)(cx + bx) + u * (float)half;
        brow_r_pts_[i].y = (float)by - tilt * u - arch_y + st.brow_r_dy * sc;
    }
    lv_line_set_points(brow_l_, brow_l_pts_, 9);
    lv_line_set_points(brow_r_, brow_r_pts_, 9);

    const int bopa_line = Clampi((int)lroundf(st.brow_opa), 0, 255);
    if (bopa_line != a_bopa_) {
        lv_obj_set_style_line_opa(brow_l_, (lv_opa_t)bopa_line, 0);
        lv_obj_set_style_line_opa(brow_r_, (lv_opa_t)bopa_line, 0);
        a_bopa_ = bopa_line;
    }
}

// ---------------------------------------------------------------------------
// animation driver
// ---------------------------------------------------------------------------

void StackChanFace::Tick() {
    const uint32_t now = lv_tick_get();
    float dt = (now - (uint32_t)last_tick_ms_) / 1000.0f;
    last_tick_ms_ = (int)now;
    if (dt <= 0.0f) {
        return;
    }
    if (dt > 0.25f) {
        dt = 0.25f;
    }

    // Application / AudioService are only valid after the app object exists.
    const bool app_ready = now > 4000;
    DeviceState state = kDeviceStateUnknown;
    bool speaking = false;
    if (app_ready) {
        state = Application::GetInstance().GetDeviceState();
        speaking = !Application::GetInstance().GetAudioService().IsPlaybackIdle();
    }

    // ---- lip sync ---------------------------------------------------------
    float voice_open = 0.0f;
    if (speaking) {
        speak_time_ += dt;
        const float a = fabsf(sinf(speak_time_ * 11.3f));
        const float b = 0.55f + 0.45f * sinf(speak_time_ * 4.1f + 0.7f);
        const float c = 0.78f + 0.22f * sinf(speak_time_ * 21.0f);
        voice_open = Clampf(0.14f + 0.72f * a * b * c, 0.0f, 0.92f);
    } else {
        speak_time_ = 0.0f;
    }
    tgt_.mouth_open = std::max(base_mouth_open_, voice_open);

    // ---- idle companion bookkeeping (borrowed from the StackChan idle firmware)
    // Any sign of life resets the quiet timer: conversation, a tap, a fresh
    // emotion. After 90 s the eyelids droop, after 120 s the face dozes off.
    if (state != kDeviceStateIdle || speaking || poke_ > 0.1f) {
        quiet_t_ = 0.0f;
        sleeping_ = false;
    } else {
        quiet_t_ += dt;
        if (quiet_t_ > 120.0f) {
            sleeping_ = true;
        }
    }

    // ---- gaze -------------------------------------------------------------
    const bool searching = (state == kDeviceStateConnecting || state == kDeviceStateActivating);
    gaze_time_ -= dt;
    if (gaze_time_ <= 0.0f) {
        if (searching) {
            gaze_x_ = ((rand() % 200) / 100.0f - 1.0f) * 14.0f;
            gaze_y_ = ((rand() % 100) / 100.0f - 0.5f) * 6.0f;
            gaze_time_ = 0.35f + (rand() % 30) / 100.0f;
        } else {
            gaze_x_ = ((rand() % 200) / 100.0f - 1.0f) * 9.0f;
            gaze_y_ = ((rand() % 100) / 100.0f - 0.5f) * 5.0f;
            gaze_time_ = 1.8f + (rand() % 30) / 10.0f;
        }
    }

    // ---- layered interpolation: eyes react fast, lips lag behind ----------
    const float k_eye = 1.0f - expf(-dt * 19.0f);
    const float k_brow = 1.0f - expf(-dt * 14.0f);
    const float k_mouth = 1.0f - expf(-dt * 9.5f);
    const float k_slow = 1.0f - expf(-dt * 7.0f);

    auto lerp = [](float& c, float t, float k) { c += (t - c) * k; };

    lerp(cur_.eye_w, tgt_.eye_w, k_eye);
    lerp(cur_.eye_h, tgt_.eye_h, k_eye);
    lerp(cur_.pupil_d, tgt_.pupil_d, k_eye);
    lerp(cur_.pupil_dx, tgt_.pupil_dx + gaze_x_, k_eye);
    lerp(cur_.pupil_dy, tgt_.pupil_dy + gaze_y_, k_eye);
    lerp(cur_.converge, tgt_.converge, k_eye);
    lerp(cur_.brow_l_dy, tgt_.brow_l_dy, k_brow);
    lerp(cur_.brow_r_dy, tgt_.brow_r_dy, k_brow);
    lerp(cur_.brow_tilt, tgt_.brow_tilt, k_brow);
    lerp(cur_.brow_opa, tgt_.brow_opa, k_slow);
    lerp(cur_.mouth_w, tgt_.mouth_w, k_mouth);
    lerp(cur_.mouth_curve, tgt_.mouth_curve, k_mouth);
    lerp(cur_.mouth_open, tgt_.mouth_open, k_mouth);
    lerp(cur_.blush, tgt_.blush, k_slow);
    lerp(cur_.wink, tgt_.wink, k_eye);
    lerp(cur_.eye_alt_amt, tgt_.eye_alt_amt, k_eye);

    // ---- blinking (fast close, slower open, occasional double blink) ------
    blink_wait_ -= dt;
    if (blink_phase_ < 0.0f && blink_wait_ <= 0.0f) {
        blink_phase_ = 0.0f;
        blink_len_ = 0.16f;
        blink_double_ = (rand() % 100) < 7;
        blink_wait_ = 2.8f + (rand() % 40) / 10.0f;
    }
    float blink = 1.0f;
    if (blink_phase_ >= 0.0f) {
        blink_phase_ += dt / blink_len_;
        if (blink_phase_ >= 1.0f) {
            blink_phase_ = -1.0f;
            if (blink_double_) {
                blink_double_ = false;
                blink_len_ = 0.14f;
                blink_wait_ = 0.08f;
            }
        } else {
            const float p = blink_phase_;
            if (p < 0.45f) {
                blink = 1.0f - powf(p / 0.45f, 0.75f) * 0.94f;
            } else {
                blink = 0.06f + powf((p - 0.45f) / 0.55f, 0.62f) * 0.94f;
            }
        }
    }

    // ---- idle micro-expressions ------------------------------------------
    if (micro_t_ > 0.0f) {
        micro_t_ -= dt;
        const float prog = Clampf(1.0f - micro_t_ / micro_len_, 0.0f, 1.0f);
        micro_amp_ = sinf(prog * 3.14159265f);
        if (micro_t_ <= 0.0f) {
            micro_amp_ = 0.0f;
            micro_wait_ = 5.0f + (rand() % 90) / 10.0f;
        }
    } else {
        micro_wait_ -= dt;
        if (micro_wait_ <= 0.0f) {
            micro_kind_ = 1 + rand() % 4;
            micro_len_ = 0.45f + (rand() % 45) / 100.0f;
            micro_t_ = micro_len_;
            micro_amp_ = 0.0f;
        }
    }

    // ---- transient overlays ----------------------------------------------
    poke_ = std::max(0.0f, poke_ - dt * 2.2f);
    motion_ = std::max(0.0f, motion_ - dt * 0.9f);

    // ---- assemble the frame ----------------------------------------------
    FaceState v = cur_;

    // breathing: 6.6 s period, 7 px at 480. It only costs an invalidation when
    // the rounded pixel offset actually changes, so the idle face stays cheap.
    const float breath_phase = (float)now * (6.2831853f / 6600.0f);
    const float sleep_scale = sleeping_ ? 1.7f : 1.0f;
    v.body_dy = sinf(breath_phase) * 7.0f * sleep_scale;

    // sleepy / asleep eyelids, without touching the emotion targets
    if (sleeping_) {
        v.eye_h *= 0.06f;
        v.brow_opa *= 0.35f;
        v.blush *= 0.5f;
    } else if (quiet_t_ > 90.0f) {
        v.eye_h *= 0.45f;
        v.mouth_curve *= 0.4f;
    }

    // device state reactions
    if (state == kDeviceStateListening) {
        v.eye_h *= 1.05f;
        v.eye_w *= 1.02f;
        v.brow_l_dy -= 4.0f;
        v.brow_r_dy -= 4.0f;
        v.converge += 7.0f;
    } else if (speaking) {
        v.brow_l_dy -= 2.0f + 3.0f * (voice_open / 0.92f);
        v.brow_r_dy -= 2.0f + 3.0f * (voice_open / 0.92f);
    }

    // idle micro-expression
    switch (micro_kind_) {
        case 1:
            v.brow_l_dy -= 12.0f * micro_amp_;
            break;
        case 2:
            v.brow_r_dy -= 12.0f * micro_amp_;
            break;
        case 3:
            v.eye_h *= 1.0f - 0.10f * micro_amp_;
            break;
        case 4:
            v.mouth_curve += 0.18f * micro_amp_;
            v.mouth_w -= 8.0f * micro_amp_;
            break;
        default:
            break;
    }

    // touch / shake overlays
    if (poke_ > 0.01f || motion_ > 0.01f) {
        const float jolt = std::max(poke_, motion_);
        v.eye_h *= 1.0f + 0.11f * jolt;
        v.eye_w *= 1.0f + 0.03f * jolt;
        v.pupil_d *= 1.0f - 0.12f * jolt;
        v.blush += 90.0f * poke_ + 55.0f * motion_;
        v.mouth_curve += 0.35f * poke_;
        v.mouth_open += 0.12f * motion_;
    }

    float blink_r = blink * (1.0f - cur_.wink);
    if (cur_.wink > 0.6f && blink_r > 0.9f) {
        blink_r = 0.06f;
    }

    Apply(v, blink, blink_r);

    // ---- adaptive frame period -------------------------------------------
    const bool busy = speaking || blink_phase_ >= 0.0f || poke_ > 0.02f || motion_ > 0.02f ||
                      micro_amp_ > 0.02f || fabsf(tgt_.eye_h - cur_.eye_h) > 0.6f ||
                      fabsf(tgt_.mouth_open - cur_.mouth_open) > 0.012f ||
                      fabsf(tgt_.mouth_curve - cur_.mouth_curve) > 0.02f ||
                      fabsf(tgt_.eye_alt_amt - cur_.eye_alt_amt) > 0.012f ||
                      fabsf(tgt_.blush - cur_.blush) > 3.0f;
    const int period = busy ? 33 : 60;
    if (period != a_period_) {
        lv_timer_set_period(timer_, (uint32_t)period);
        a_period_ = period;
    }
}
