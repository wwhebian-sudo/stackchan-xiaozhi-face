#include "M5IOE1.h"
#include "M5PM1.h"
#include "application.h"
#include "backlight.h"
#include "codecs/box_audio_codec.h"
#include "config.h"
#include "display/lcd_display.h"
#include "esp_lcd_touch_cst3530.h"
#include "mcp_server.h"
#include "stackchan_face.h"
#include "stackchan_servo.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include <cmath>
#include "wifi_board.h"
#include "wifi_manager.h"

#include <driver/i2c_master.h>
#include <esp_idf_version.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <initializer_list>

#include <esp_lvgl_port.h>
#include <esp_timer.h>
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st7102.h"
#include "esp_ldo_regulator.h"

#define TAG "M5StackCoreP4X"

static const st7102_lcd_init_cmd_t st7102_init_cmds[] = {
    {.cmd = 0x99, .data = (uint8_t[]){0x71, 0x02, 0xA2}, .data_bytes = 3, .delay_ms = 0},
    {.cmd = 0x99, .data = (uint8_t[]){0x71, 0x02, 0xA3}, .data_bytes = 3, .delay_ms = 0},
    {.cmd = 0x99, .data = (uint8_t[]){0x71, 0x02, 0xA4}, .data_bytes = 3, .delay_ms = 0},
    {.cmd = 0x78, .data = (uint8_t[]){0x21}, .data_bytes = 1, .delay_ms = 0},
    {.cmd = 0x79, .data = (uint8_t[]){0xCF}, .data_bytes = 1, .delay_ms = 0},
    {.cmd = 0xB0,
     .data = (uint8_t[]){0x22, 0x43, 0x1E, 0x43, 0x2F, 0x57, 0x57},
     .data_bytes = 7,
     .delay_ms = 0},
    {.cmd = 0xB7, .data = (uint8_t[]){0x7D, 0x7D}, .data_bytes = 2, .delay_ms = 0},
    {.cmd = 0xBF, .data = (uint8_t[]){0x7A, 0x7A}, .data_bytes = 2, .delay_ms = 0},
    {.cmd = 0xC8,
     .data =
         (uint8_t[]){0x00, 0x00, 0x13, 0x23, 0x3E, 0x00, 0x6A, 0x03, 0xB0, 0x06, 0x11, 0x0F, 0x07,
                     0x85, 0x03, 0x21, 0xD5, 0x01, 0x18, 0x00, 0x22, 0x56, 0x0F, 0x98, 0x0A, 0x32,
                     0xF8, 0x0D, 0x48, 0x0F, 0xF3, 0x80, 0x0F, 0xAC, 0xC1, 0x03, 0xC4},
     .data_bytes = 37,
     .delay_ms = 0},
    {.cmd = 0xC9,
     .data =
         (uint8_t[]){0x00, 0x00, 0x13, 0x23, 0x3E, 0x00, 0x6A, 0x03, 0xB0, 0x06, 0x11, 0x0F, 0x07,
                     0x85, 0x03, 0x21, 0xD5, 0x01, 0x18, 0x00, 0x22, 0x56, 0x0F, 0x98, 0x0A, 0x32,
                     0xF8, 0x0D, 0x48, 0x0F, 0xF3, 0x80, 0x0F, 0xAC, 0xC1, 0x03, 0xC4},
     .data_bytes = 37,
     .delay_ms = 0},
    {.cmd = 0xD7,
     .data = (uint8_t[]){0x10, 0x0C, 0x02, 0x19, 0x40, 0x40},
     .data_bytes = 6,
     .delay_ms = 0},
    {.cmd = 0xA3,
     .data = (uint8_t[]){0x40, 0x03, 0x80, 0xCF, 0x44, 0x00, 0x00, 0x00, 0x02, 0x05, 0x6F,
                         0x6F, 0x00, 0x1A, 0x00, 0x45, 0x05, 0x00, 0x00, 0x00, 0x00, 0x46,
                         0x00, 0x00, 0x02, 0x20, 0x52, 0x00, 0x05, 0x00, 0x00, 0xFF},
     .data_bytes = 32,
     .delay_ms = 0},
    {.cmd = 0xA6,
     .data = (uint8_t[]){0x02, 0x00, 0x24, 0x55, 0x35, 0x00, 0x38, 0x00, 0x97, 0x97, 0x00,
                         0x24, 0x55, 0x36, 0x00, 0x37, 0x00, 0x97, 0x97, 0x02, 0xAC, 0x51,
                         0x3A, 0x00, 0x00, 0x00, 0x97, 0x97, 0x00, 0xAC, 0x21, 0x00, 0x0B,
                         0x00, 0x00, 0x97, 0x97, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00},
     .data_bytes = 44,
     .delay_ms = 0},
    {.cmd = 0xA7,
     .data = (uint8_t[]){0x19, 0x19, 0x00, 0x64, 0x40, 0x07, 0x16, 0x40, 0x00, 0x04, 0x03, 0x97,
                         0x97, 0x00, 0x64, 0x40, 0x25, 0x34, 0x00, 0x00, 0x02, 0x01, 0x97, 0x97,
                         0x00, 0x64, 0x40, 0x4B, 0x5A, 0x00, 0x00, 0x02, 0x01, 0x97, 0x97, 0x00,
                         0x24, 0x40, 0x69, 0x78, 0x00, 0x00, 0x00, 0x00, 0x97, 0x97, 0x00, 0x44},
     .data_bytes = 48,
     .delay_ms = 0},
    {.cmd = 0xAC,
     .data =
         (uint8_t[]){0x11, 0x08, 0x13, 0x0A, 0x18, 0x1A, 0x1B, 0x00, 0x06, 0x03, 0x19, 0x1B, 0x1B,
                     0x1B, 0x18, 0x1B, 0x10, 0x09, 0x12, 0x0B, 0x18, 0x1A, 0x1B, 0x02, 0x06, 0x01,
                     0x19, 0x1B, 0x1B, 0x1B, 0x18, 0x1B, 0xFF, 0x67, 0xFF, 0x67, 0x00},
     .data_bytes = 37,
     .delay_ms = 0},
    {.cmd = 0xAD,
     .data = (uint8_t[]){0xCC, 0x40, 0x46, 0x11, 0x04, 0x6F, 0x6F},
     .data_bytes = 7,
     .delay_ms = 0},
    {.cmd = 0xE8,
     .data = (uint8_t[]){0x30, 0x07, 0x00, 0xB3, 0xB3, 0x9C, 0x00, 0xE2, 0x04, 0x00, 0x00, 0x00,
                         0x00, 0xEF},
     .data_bytes = 14,
     .delay_ms = 0},
    {.cmd = 0x75, .data = (uint8_t[]){0x03, 0x04}, .data_bytes = 2, .delay_ms = 0},
    {.cmd = 0xE7,
     .data = (uint8_t[]){0x8B, 0x3C, 0x00, 0x0C, 0xF0, 0x5D, 0x00, 0x5D, 0x00, 0x5D, 0x00,
                         0x5D, 0x00, 0xFF, 0x00, 0x08, 0x7B, 0x00, 0x00, 0xC8, 0x6A, 0x5A,
                         0x08, 0x1A, 0x3C, 0x00, 0x71, 0x01, 0x8C, 0x01, 0x7F, 0xF0, 0x22},
     .data_bytes = 33,
     .delay_ms = 0},
    {.cmd = 0xE9,
     .data = (uint8_t[]){0x3C, 0x7F, 0x08, 0x07, 0x1A, 0x7A, 0x22, 0x1A, 0x33},
     .data_bytes = 9,
     .delay_ms = 0},
    {.cmd = 0x11, .data = NULL, .data_bytes = 0, .delay_ms = 20},
    {.cmd = 0x36, .data = (uint8_t[]){0b11}, .data_bytes = 1, .delay_ms = 0},
    {.cmd = 0x29, .data = NULL, .data_bytes = 0, .delay_ms = 20},
    {.cmd = 0x35, .data = (uint8_t[]){0x00}, .data_bytes = 1, .delay_ms = 0},
    {.cmd = 0x29, .data = NULL, .data_bytes = 0, .delay_ms = 0}};

static int BatteryLevelFromVoltage(uint16_t voltage_mv) {
    static constexpr uint16_t curve[][2] = {
        {3300, 0},  {3500, 5},  {3600, 10}, {3700, 20}, {3750, 30}, {3790, 40},
        {3830, 50}, {3870, 60}, {3920, 70}, {3980, 80}, {4070, 90}, {4200, 100},
    };

    if (voltage_mv <= curve[0][0]) {
        return 0;
    }
    for (size_t i = 1; i < sizeof(curve) / sizeof(curve[0]); ++i) {
        if (voltage_mv <= curve[i][0]) {
            const int voltage_range = curve[i][0] - curve[i - 1][0];
            const int level_range = curve[i][1] - curve[i - 1][1];
            return curve[i - 1][1] +
                   ((voltage_mv - curve[i - 1][0]) * level_range + voltage_range / 2) /
                       voltage_range;
        }
    }
    return 100;
}

class M5IoE1Backlight : public Backlight {
public:
    explicit M5IoE1Backlight(M5IOE1* ioe) : ioe_(ioe) {}

    void SetBrightnessImpl(uint8_t brightness) override {
        if (!ioe_) {
            return;
        }
        ioe_->setPwmDuty(M5IOE1_PWM_CH1, brightness, false, true);
        brightness_ = brightness;
    }

private:
    M5IOE1* ioe_;
};

class M5StackCoreP4XDisplay : public MipiLcdDisplay {
public:
    M5StackCoreP4XDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel)
        : MipiLcdDisplay(panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X,
                         DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY) {
        if (display_ != nullptr && Lock(0)) {
            // 0, not 180: with 180 the status bar and every label rendered upside down and
            // mirrored, which is exactly what the bench photos showed.
            lv_display_set_rotation(display_, LV_DISPLAY_ROTATION_0);
            Unlock();
        }
    }

    void SetupUI() override {
        MipiLcdDisplay::SetupUI();
        DisplayLockGuard lock(this);

        // The rotation has to be applied here, not in the constructor: the constructor's
        // try-lock never wins against the LVGL task, so the whole block was skipped and the
        // panel stayed in its native (upside-down) orientation. SetupUI already holds the lock.
        if (display_ != nullptr) {
            lv_display_set_rotation(display_, LV_DISPLAY_ROTATION_180);
            ESP_LOGI(TAG, "display rotation set to 180 (panel native is upside down)");
        }

        // Replace the stock emoji widget with a procedurally drawn StackChan face.
        if (emoji_box_ != nullptr) {
            lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        }
        if (emoji_image_ != nullptr) {
            lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
        }
        // container_ paints an opaque background and sits above the screen, so a
        // face parented to the screen is completely hidden behind it. Parent the
        // face to container_ instead and keep it at the bottom of that stack.
        lv_obj_t* face_parent = (container_ != nullptr) ? container_ : lv_screen_active();
        face_.Create(face_parent, DISPLAY_WIDTH, DISPLAY_HEIGHT);
        ESP_LOGI(TAG, "StackChan face parented to %s",
                 (container_ != nullptr) ? "container" : "screen");

        // The stock chat UI has no touch action. Register the screen and its
        // full-size containers so a tap anywhere toggles the conversation.
        for (lv_obj_t* obj : {lv_screen_active(), container_, content_}) {
            if (obj == nullptr) {
                continue;
            }
            lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(obj, OnTap, LV_EVENT_CLICKED, this);
        }

        // Chat bubbles are created after SetupUI(). Bubble their click events
        // to the chat container instead of letting them swallow the tap.
        if (content_ != nullptr) {
            lv_obj_add_event_cb(
                content_,
                [](lv_event_t* event) {
                    auto* chat = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
                    uint32_t count = lv_obj_get_child_cnt(chat);
                    if (count > 0) {
                        lv_obj_add_flag(lv_obj_get_child(chat, count - 1),
                                        LV_OBJ_FLAG_EVENT_BUBBLE);
                    }
                },
                LV_EVENT_CHILD_CREATED, content_);
        }
    }

    bool SetEmotion(const char* emotion) override {
        bool ok = MipiLcdDisplay::SetEmotion(emotion);
        DisplayLockGuard lock(this);
        // Keep the stock emoji widget hidden: the face is drawn by StackChanFace.
        if (emoji_box_ != nullptr) {
            lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        }
        if (emoji_image_ != nullptr) {
            lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
        }
        face_.SetEmotion(emotion);
        return ok;
    }

    // True while the face has dozed off after a long quiet spell; the neck bows then.
    bool FaceSleeping() const { return face_.IsSleeping(); }

private:
    StackChanFace face_;

    static void OnTap(lv_event_t* event) {
        auto* self = static_cast<M5StackCoreP4XDisplay*>(lv_event_get_user_data(event));
        if (self != nullptr) {
            // Let the face react to being touched before the state machine runs.
            self->face_.Poke();
        }
        ESP_LOGI(TAG, "Touch tap: toggling chat state");
        Application::GetInstance().ToggleChatState();
    }
};

using TouchReadDataFn = esp_err_t (*)(esp_lcd_touch_handle_t);
static TouchReadDataFn cst3530_read_data = nullptr;

static esp_err_t ReadCst3530DataForLvgl(esp_lcd_touch_handle_t touch) {
    if (cst3530_read_data == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = cst3530_read_data(touch);
    if (err != ESP_OK) {
        // esp_lvgl_port aborts on any touch read error. A bad CST3530 frame is
        // recoverable, so discard it and wait for the next touch interrupt.
        portENTER_CRITICAL(&touch->data.lock);
        touch->data.points = 0;
        portEXIT_CRITICAL(&touch->data.lock);
    }
    return ESP_OK;
}

class M5StackCoreP4XBoard;

// Bring-up probe, run a few seconds after boot so the log has settled and the
// I2C/LCD bring-up is not disturbed.
// Keeps the device from sitting on the provisioning screen forever: xiaozhi saves
// the credentials and stops the config AP, but the app state can stay at
// kWifiConfiguring, which used to look like "配完网还得手动重启".
// Only when the config AP is already gone, so an unfinished provisioning session
// is never interrupted.
static void WifiConfigWatchdog(void* arg) {
    static int stuck_since = 0;
    static int activating_since = 0;
    const DeviceState state = Application::GetInstance().GetDeviceState();
    const int now_s = (int)(esp_timer_get_time() / 1000000);

    // 1) Credentials saved and the config AP is gone, but the app state never left
    //    wifi_configuring (normal activation takes ~1.5 s).
    const bool configuring = state == kDeviceStateWifiConfiguring;
    if (!configuring || WifiManager::GetInstance().IsConfigMode()) {
        stuck_since = 0;
    } else if (stuck_since == 0) {
        stuck_since = now_s;
    } else if (now_s - stuck_since > 15) {
        ESP_LOGW(TAG, "credentials saved but still in Wi-Fi config state, restarting");
        esp_restart();
    }

    // 2) Activation task never finished: xTaskCreate() for it needs 8 KB of internal
    //    RAM and silently returns nullptr when the heap is exhausted, which leaves the
    //    state machine parked in "activating" until someone power-cycles the board.
    if (state == kDeviceStateActivating) {
        if (activating_since == 0) {
            activating_since = now_s;
        } else if (now_s - activating_since > 40) {
            ESP_LOGW(TAG, "stuck in activating for %d s, restarting", now_s - activating_since);
            esp_restart();
        }
    } else {
        activating_since = 0;
    }
}

static void IdleNeckTimer(void* arg);
static void ServoProbeTask(void* arg);

class M5StackCoreP4XBoard : public WifiBoard {
private:
    LcdDisplay* display_;
    i2c_master_bus_handle_t i2c_bus_;
    esp_lcd_panel_io_handle_t touch_io_;
    esp_lcd_touch_handle_t touch_;
    lv_indev_t* touch_indev_;
    M5IOE1 ioe_;
    M5PM1* pmic_;
    M5IoE1Backlight* backlight_;
    bool audio_power_initialized_;
    StackChanServo servo_;
    // Servo traffic comes from two places: the boot probe task and MCP tool calls made while
    // the robot is talking. One mutex keeps a voice command from interleaving with the probe.
    SemaphoreHandle_t servo_lock_ = nullptr;
    std::atomic<bool> neck_ready_{false};
    std::atomic<bool> neck_torque_{false};
    // Set by any model/tool driven move. The idle sway backs off for a few seconds
    // afterwards so a command like "look at me" is not immediately undone.
    std::atomic<uint32_t> last_neck_cmd_us_{0};

    // idle sway state (only touched from the esp_timer callback)
    esp_timer_handle_t idle_timer_ = nullptr;
    float idle_yaw_deg_ = 0.0f;
    float idle_yaw_target_ = 0.0f;
    uint32_t idle_next_glance_ms_ = 0;
    uint32_t idle_glance_until_ms_ = 0;
    uint32_t idle_last_write_ms_ = 0;
    uint32_t idle_last_log_ms_ = 0;
    uint32_t idle_t0_ms_ = 0;
    int idle_last_yaw_raw_ = -9999;
    int idle_last_pitch_raw_ = -9999;

// True while the face has dozed off after a long quiet spell; the neck bows then.
    bool FaceSleeping() const {
        auto* d = static_cast<M5StackCoreP4XDisplay*>(display_);
        return d != nullptr && d->FaceSleeping();
    }

public:
    // Bring-up diagnostics for the StackChan base: scans the base I2C for the
    // PY32 / touch / fuel gauge and probes the servo bus.
    void RunServoProbe();
    bool IsNeckReady() const { return neck_ready_.load(); }

    // Idle companion behaviour: gentle breathing pitch and the occasional glance,
    // the same idea as the StackChan idle firmware (blink / breath / gaze / glance).
    // Driven by esp_timer, not its own task: internal RAM on this board is tight
    // enough that a 3 KB task stack fails to allocate.
    void StepIdleNeck();

private:
    static constexpr float kRawPerDeg = 3.2f;  // SCSCL: 1 deg = 3.2 raw on both axes

    static int RawFromDeg(int deg, int zero) {
        return zero + static_cast<int>(lroundf(deg * kRawPerDeg));
    }

    static int DegFromRaw(int raw, int zero) {
        return static_cast<int>(lroundf((raw - zero) / kRawPerDeg));
    }

    void LockServo() {
        if (servo_lock_ != nullptr) {
            xSemaphoreTake(servo_lock_, portMAX_DELAY);
        }
    }

    void UnlockServo() {
        if (servo_lock_ != nullptr) {
            xSemaphoreGive(servo_lock_);
        }
    }

    // Non-blocking: the servo's own GOAL_TIME field does the interpolation, so the call returns
    // while the head is still moving and speech/expressions keep running.
    bool MoveNeck(int yaw_deg, int pitch_deg, int duration_ms) {
        if (!neck_ready_) {
            return false;
        }
        last_neck_cmd_us_ = (uint32_t)esp_timer_get_time();
        LockServo();
        const bool yaw_ok = servo_.WritePosRaw(StackChanServo::kYawId,
                                              RawFromDeg(yaw_deg, StackChanServo::kYawZero),
                                              duration_ms, 0);
        const bool pitch_ok = servo_.WritePosRaw(StackChanServo::kPitchId,
                                                RawFromDeg(pitch_deg, StackChanServo::kPitchZero),
                                                duration_ms, 0);
        UnlockServo();
        return yaw_ok && pitch_ok;
    }

    // True when both axes reported a sane present position.
    bool QueryNeck(int* yaw_deg, int* pitch_deg) {
        if (!neck_ready_) {
            return false;
        }
        LockServo();
        const int yaw_raw = servo_.ReadWord(StackChanServo::kYawId, 56);
        const int pitch_raw = servo_.ReadWord(StackChanServo::kPitchId, 56);
        UnlockServo();
        if (yaw_raw < 0 || yaw_raw > 1000 || pitch_raw < 0 || pitch_raw > 1000) {
            return false;
        }
        *yaw_deg = DegFromRaw(yaw_raw, StackChanServo::kYawZero);
        *pitch_deg = DegFromRaw(pitch_raw, StackChanServo::kPitchZero);
        return true;
    }

    bool SetNeckTorque(bool on) {
        if (!neck_ready_) {
            return false;
        }
        LockServo();
        const bool a = servo_.WriteByte(StackChanServo::kYawId, 40, on ? 1 : 0);
        const bool b = servo_.WriteByte(StackChanServo::kPitchId, 40, on ? 1 : 0);
        UnlockServo();
        if (a && b) {
            neck_torque_ = on;
        }
        return a && b;
    }

    // The tool surface the model talks to. Registered once, unconditionally: the neck may still
    // be booting, and a tool that reports "the neck is not up yet" is better than a tool that
    // appears and disappears, because the model's tool list is fixed at session start.
    void InitializeNeckTools() {
        auto& mcp_server = McpServer::GetInstance();

        mcp_server.AddTool(
            "self.neck.get_angles",
            "Where the head is pointing now: yaw in degrees (horizontal, negative is its left) "
            "and pitch in degrees (vertical, larger is further up), plus whether torque is on.",
            PropertyList(),
            [this](const PropertyList&) -> ToolResult {
                int yaw = 0;
                int pitch = 0;
                if (!QueryNeck(&yaw, &pitch)) {
                    return std::unexpected("the neck is not answering; the servos may be "
                                           "unpowered or the base is not connected");
                }
                cJSON* root = cJSON_CreateObject();
                cJSON_AddNumberToObject(root, "yaw", yaw);
                cJSON_AddNumberToObject(root, "pitch", pitch);
                cJSON_AddBoolToObject(root, "torque", neck_torque_.load());
                return root;
            });

        mcp_server.AddTool(
            "self.neck.set_angles",
            "Turn the head to an absolute yaw and pitch. Returns immediately, the head keeps "
            "moving while you speak. Yaw 0 is straight ahead, negative is its left, positive is "
            "its right. Pitch 5 is level, larger values look up. Use this whenever the user asks "
            "you to look at them, look around, nod, or turn your head.",
            PropertyList({
                Property("yaw", kPropertyTypeInteger, -90, 90),
                Property("pitch", kPropertyTypeInteger, 5, 85),
                Property("duration_ms", kPropertyTypeInteger, 600, 120, 5000),
            }),
            [this](const PropertyList& properties) -> ToolResult {
                if (!neck_ready_) {
                    return std::unexpected("the neck did not come up; the head cannot move");
                }
                if (!neck_torque_.load()) {
                    return std::unexpected("torque is off; call self.neck.set_torque with on=true "
                                           "before moving the head");
                }
                const int yaw = properties["yaw"].value<int>();
                const int pitch = properties["pitch"].value<int>();
                const int duration = properties["duration_ms"].value<int>();
                if (!MoveNeck(yaw, pitch, duration)) {
                    return std::unexpected("the servos did not acknowledge the move");
                }
                ESP_LOGI(TAG, "neck -> yaw %d pitch %d in %d ms", yaw, pitch, duration);
                cJSON* root = cJSON_CreateObject();
                cJSON_AddNumberToObject(root, "yaw", yaw);
                cJSON_AddNumberToObject(root, "pitch", pitch);
                cJSON_AddNumberToObject(root, "duration_ms", duration);
                return root;
            });

        mcp_server.AddTool(
            "self.neck.set_torque",
            "Hold the head in place, or let go of it so it can be posed by hand. Turning torque "
            "back on holds wherever the head currently is. Required before any move if the servo "
            "has been released.",
            PropertyList({
                Property("on", kPropertyTypeBoolean),
            }),
            [this](const PropertyList& properties) -> ToolResult {
                if (!neck_ready_) {
                    return std::unexpected("the neck did not come up; the servos are not talking");
                }
                const bool on = properties["on"].value<bool>();
                if (!SetNeckTorque(on)) {
                    return std::unexpected("the servos did not acknowledge the torque change");
                }
                return on;
            });

        mcp_server.AddTool("self.neck.center",
                           "Return the head to straight ahead and level. Use this to reset the "
                           "pose after looking around.",
                           PropertyList(), [this](const PropertyList&) -> ToolResult {
                               if (!neck_ready_) {
                                   return std::unexpected("the neck did not come up");
                               }
                               if (!MoveNeck(0, 5, 800)) {
                                   return std::unexpected("the servos did not accept the move");
                               }
                               return true;
                           });

        ESP_LOGI(TAG, "neck tools registered: get_angles, set_angles, set_torque, center");
    }
    void InitializeI2c() {
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = SYS_I2C_PORT,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags =
                {
                    .enable_internal_pullup = true,
                },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    void I2cDetect() {
        uint8_t address;
        printf("     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\r\n");
        for (int i = 0; i < 128; i += 16) {
            printf("%02x: ", i);
            for (int j = 0; j < 16; j++) {
                fflush(stdout);
                address = i + j;
                esp_err_t ret = i2c_master_probe(i2c_bus_, address, pdMS_TO_TICKS(200));
                if (ret == ESP_OK) {
                    printf("%02x ", address);
                } else if (ret == ESP_ERR_TIMEOUT) {
                    printf("UU ");
                } else {
                    printf("-- ");
                }
            }
            printf("\r\n");
        }
    }

    void InitializePm1() {
        // CoreP4X uses PM1 at M5PM1_DEFAULT_ADDR (0x6E) on the 100 kHz system I2C bus.
        ESP_LOGI(TAG, "M5Stack PMIC Init.");
        pmic_ = new M5PM1();
        if (pmic_->begin(i2c_bus_, M5PM1_DEFAULT_ADDR, M5PM1_I2C_FREQ_100K) != M5PM1_OK) {
            ESP_LOGE(TAG, "M5PM1 begin failed");
            delete pmic_;
            pmic_ = nullptr;
            return;
        }
        if (pmic_->setChargeEnable(true) != M5PM1_OK) {
            ESP_LOGE(TAG, "Failed to enable battery charging");
        }

        // The StackChan base is fed from the 5V rail on the M5-Bus, which comes from
        // the PMIC BOOST/DCDC output. Those enables are cleared by a power cycle or a
        // download-mode reset, and without them the base is electrically dead: the
        // PY32 at 0x6F stops ACKing and the servos never answer PING.
        pmic_->setDcdcEnable(true);
        pmic_->setBoostEnable(true);
        pmic_->boostSetPowerHold(true);
        uint16_t vin_out = 0;
        if (pmic_->read5VInOut(&vin_out) == M5PM1_OK) {
            ESP_LOGI(TAG, "5V rail (M5-Bus) = %u mV", vin_out);
        }
        uint8_t device_id = 0, model = 0, hw_rev = 0, sw_rev = 0;
        if (pmic_->getDeviceId(&device_id) == M5PM1_OK &&
            pmic_->getDeviceModel(&model) == M5PM1_OK && pmic_->getHwVersion(&hw_rev) == M5PM1_OK &&
            pmic_->getSwVersion(&sw_rev) == M5PM1_OK) {
            ESP_LOGI(TAG, "PMIC: ID=0x%02X Model=0x%02X HW=0x%02X SW=0x%02X", device_id, model,
                     hw_rev, sw_rev);
        }
    }

    void InitializeIoExpander() {
        // CoreP4X uses the configurable M5IOE1 address 0x4F.
        if (ioe_.begin(i2c_bus_, 0x4F, M5IOE1_I2C_FREQ_DEFAULT, M5IOE1_INT_MODE_POLLING) !=
            M5IOE1_OK) {
            ESP_LOGE(TAG, "M5IOE1 begin failed");
            return;
        }

        // Order matches reference bsp_display_brightness_init + bsp_display_start_with_config
        // (display.cpp).

        // 0) Shared 3V3 rail. IOE1 pin 12 gates the 3V3 supply of the M5-Bus +3.3V pin (the
        //    StackChan base: PY32 @0x6F, INA226 @0x41, NFC @0x50, Si12T @0x68) as well as the
        //    TF card and onboard sensors. It is OFF after every reset unless driven high here
        //    (M5Unified::Power_Class::begin does exactly this on CoreP4X); without it the whole
        //    robot base is electrically silent.
        ioe_.pinMode(M5IOE1_PIN_12, OUTPUT);
        ioe_.setDriveMode(M5IOE1_PIN_12, M5IOE1_DRIVE_PUSHPULL);
        ioe_.digitalWrite(M5IOE1_PIN_12, HIGH);
        vTaskDelay(pdMS_TO_TICKS(20));
        ESP_LOGI(TAG, "3V3 rail (IOE1 G12) enabled, readback=%d", ioe_.digitalRead(M5IOE1_PIN_12));
        I2cDetect();

        // Charging status is active low on M5IOE1 G6.
        ioe_.pinMode(IOE1_PIN_CHARGE_STATE, INPUT_PULLUP);

        // 1) Backlight on G9 / PWM1
        ioe_.pinMode(IOE1_PIN_LCD_BL, OUTPUT);
        ioe_.setDriveMode(IOE1_PIN_LCD_BL, M5IOE1_DRIVE_PUSHPULL);
        ioe_.digitalWrite(IOE1_PIN_LCD_BL, HIGH);
        ioe_.setPwmFrequency(1000);
        ioe_.setPwmDuty(M5IOE1_PWM_CH1, 0, false, true);

        // 2) TP_RST G8
        ioe_.pinMode(IOE1_PIN_TOUCH_RST, OUTPUT);
        ioe_.setDriveMode(IOE1_PIN_TOUCH_RST, M5IOE1_DRIVE_PUSHPULL);
        ioe_.digitalWrite(IOE1_PIN_TOUCH_RST, LOW);
        vTaskDelay(pdMS_TO_TICKS(10));
        ioe_.digitalWrite(IOE1_PIN_TOUCH_RST, HIGH);
        vTaskDelay(pdMS_TO_TICKS(50));

        // 3) LCD_PWR G10, LCD_RST G11
        ioe_.pinMode(IOE1_PIN_LCD_PWR, OUTPUT);
        ioe_.setDriveMode(IOE1_PIN_LCD_PWR, M5IOE1_DRIVE_PUSHPULL);
        ioe_.digitalWrite(IOE1_PIN_LCD_PWR, HIGH);

        ioe_.pinMode(IOE1_PIN_LCD_RST, OUTPUT);
        ioe_.setDriveMode(IOE1_PIN_LCD_RST, M5IOE1_DRIVE_PUSHPULL);
        ioe_.digitalWrite(IOE1_PIN_LCD_RST, HIGH);

        vTaskDelay(pdMS_TO_TICKS(20));
    }

    void InitializeAudioPower() {
        // Match AiFlow CoreP4X: mute the PA while powering the codecs, then enable it after 20 ms.
        for (uint8_t pin : {uint8_t(IOE1_PIN_AUDIO_PWR), uint8_t(IOE1_PIN_PA_EN)}) {
            ioe_.pinMode(pin, OUTPUT);
            ioe_.setDriveMode(pin, M5IOE1_DRIVE_PUSHPULL);
        }
        ioe_.digitalWrite(IOE1_PIN_PA_EN, LOW);
        ioe_.digitalWrite(IOE1_PIN_AUDIO_PWR, HIGH);
        vTaskDelay(pdMS_TO_TICKS(20));
        ioe_.digitalWrite(IOE1_PIN_PA_EN, HIGH);
    }

    static esp_err_t bsp_enable_dsi_phy_power() {
        static esp_ldo_channel_handle_t phy_pwr_chan = nullptr;
        esp_ldo_channel_config_t ldo_cfg = {
            .chan_id = MIPI_DSI_PHY_PWR_LDO_CHAN,
            .voltage_mv = MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV,
        };
        esp_err_t ret = esp_ldo_acquire_channel(&ldo_cfg, &phy_pwr_chan);
        if (ret != ESP_OK) {
            return ret;
        }
        ESP_LOGI(TAG, "MIPI DSI PHY powered on");
        return ESP_OK;
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;
        esp_lcd_dsi_bus_handle_t mipi_dsi_bus = nullptr;

        ESP_ERROR_CHECK(bsp_enable_dsi_phy_power());

        /* create MIPI DSI bus first, it will initialize the DSI PHY as well */
        esp_lcd_dsi_bus_config_t bus_config = {
            .bus_id = 0,
            .num_data_lanes = DISPLAY_MIPI_LANE_NUM,
            .phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT,
            .lane_bit_rate_mbps = DISPLAY_MIPI_LANE_BITRATE_MBPS,
        };
        ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_config, &mipi_dsi_bus));

        ESP_LOGI(TAG, "Install MIPI DSI LCD control panel");
        // we use DBI interface to send LCD commands and parameters
        esp_lcd_dbi_io_config_t dbi_config = {
            .virtual_channel = 0,
            .lcd_cmd_bits = 8,    // according to the LCD spec
            .lcd_param_bits = 8,  // according to the LCD spec
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(mipi_dsi_bus, &dbi_config, &io));

        // Wait for MIPI DSI PHY to be ready
        vTaskDelay(pdMS_TO_TICKS(50));

        ESP_LOGI(TAG, "Install LCD driver of st7102");
        esp_lcd_dpi_panel_config_t dpi_config = {
            .virtual_channel = 0,
            .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
            .dpi_clock_freq_mhz = DISPLAY_PIXEL_CLOCK_MHZ,  // 480x480 60Hz RGB565
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
            .in_color_format = LCD_COLOR_FMT_RGB565,
            .out_color_format = LCD_COLOR_FMT_RGB565,
#else
            .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,  // RGB565 for 16 bits_per_pixel
            .in_color_format = LCD_COLOR_FMT_RGB565,
            .out_color_format = LCD_COLOR_FMT_RGB565,
#endif
            .num_fbs = 2,  // Double buffering for better performance
            .video_timing =
                {
                    .h_size = DISPLAY_WIDTH,
                    .v_size = DISPLAY_HEIGHT,
                    .hsync_pulse_width = DISPLAY_HSYNC_PW,
                    .hsync_back_porch = DISPLAY_HSYNC_BP,
                    .hsync_front_porch = DISPLAY_HSYNC_FP,
                    .vsync_pulse_width = DISPLAY_VSYNC_PW,
                    .vsync_back_porch = DISPLAY_VSYNC_BP,
                    .vsync_front_porch = DISPLAY_VSYNC_FP,
                },
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 0, 0)
            .flags = {.use_dma2d = true},
#endif
        };

        st7102_vendor_config_t vendor_config = {
            .init_cmds = st7102_init_cmds,
            .init_cmds_size = sizeof(st7102_init_cmds) / sizeof(st7102_init_cmds[0]),
            .mipi_config =
                {
                    .dsi_bus = mipi_dsi_bus,
                    .dpi_config = &dpi_config,
                },
            .flags =
                {
                    .use_mipi_interface = 1,
                },
        };

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.vendor_config = &vendor_config;

        ESP_ERROR_CHECK(esp_lcd_new_panel_st7102(io, &panel_config, &panel));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

        ESP_LOGI(TAG, "Display initialized with resolution %dx%d", DISPLAY_WIDTH, DISPLAY_HEIGHT);

        display_ = new M5StackCoreP4XDisplay(io, panel);
    }

    void InitializeTouch() {
        const esp_lcd_touch_config_t touch_config = {
            .x_max = DISPLAY_WIDTH,
            .y_max = DISPLAY_HEIGHT,
            .rst_gpio_num = GPIO_NUM_NC,
            .int_gpio_num = TOUCH_INT_PIN,
            .levels =
                {
                    .reset = 0,
                    .interrupt = 0,
                },
            .flags =
                {
                    .swap_xy = 0,
                    // The panel is rotated 180 degrees in LVGL. Apply the same
                    // transform to raw CST3530 coordinates.
                    .mirror_x = 1,
                    .mirror_y = 1,
                },
            // The registry driver sends the controller's 32-bit commands
            // directly through the new I2C master API.
            .driver_data = i2c_bus_,
        };

        // waveshare/esp_lcd_touch_cst3530 1.0.0 initializes dev_addr after
        // scl_speed_hz, which is rejected by this C++ build. Keep the vendor
        // values while following ESP-IDF's declaration order.
        esp_lcd_panel_io_i2c_config_t touch_io_config = {
            .dev_addr = ESP_LCD_TOUCH_IO_I2C_CST3530_ADDRESS,
            .scl_speed_hz = 100000,
            .control_phase_bytes = 1,
            .dc_bit_offset = 0,
            .lcd_cmd_bits = 8,
            .flags =
                {
                    .disable_control_phase = 1,
                },
        };
        esp_err_t err = esp_lcd_new_panel_io_i2c(i2c_bus_, &touch_io_config, &touch_io_);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to create CST3530 I2C IO: %s", esp_err_to_name(err));
            return;
        }

        err = esp_lcd_touch_new_i2c_cst3530(touch_io_, &touch_config, &touch_);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to initialize CST3530 touch: %s", esp_err_to_name(err));
            esp_lcd_panel_io_del(touch_io_);
            touch_io_ = nullptr;
            return;
        }

        cst3530_read_data = touch_->read_data;
        touch_->read_data = ReadCst3530DataForLvgl;

        lv_display_t* lv_display = lv_display_get_default();
        if (lv_display == nullptr) {
            ESP_LOGE(TAG, "Cannot register touch input without an LVGL display");
            return;
        }
        const lvgl_port_touch_cfg_t lv_touch_config = {
            .disp = lv_display,
            .handle = touch_,
        };
        touch_indev_ = lvgl_port_add_touch(&lv_touch_config);
        if (touch_indev_ == nullptr) {
            ESP_LOGE(TAG, "Failed to register CST3530 touch input");
            return;
        }
        ESP_LOGI(TAG, "CST3530 touch initialized at I2C address 0x%02X",
                 ESP_LCD_TOUCH_IO_I2C_CST3530_ADDRESS);
    }

public:
    M5StackCoreP4XBoard()
        : display_(nullptr),
          i2c_bus_(nullptr),
          touch_io_(nullptr),
          touch_(nullptr),
          touch_indev_(nullptr),
          pmic_(nullptr),
          backlight_(nullptr),
          audio_power_initialized_(false) {
        InitializeI2c();
        I2cDetect();
        InitializePm1();
        InitializeIoExpander();
        InitializeDisplay();
        InitializeTouch();
        backlight_ = new M5IoE1Backlight(&ioe_);
        backlight_->SetBrightness(90);

        // Probe the servo bus from a short-lived task instead of the constructor:
        // the board ctor finishes barely 4 ms before the state machine starts, and
        // UART transactions inside it proved unreliable to observe.
        // Grab the UART driver here, while the heap is still huge: 1 Mbps 8N1 on
        // TX=GPIO39 / RX=GPIO12 are the driver defaults.
        if (!servo_.Begin()) {
            ESP_LOGW(TAG, "early servo bus init failed, probe will retry");
        }
        servo_lock_ = xSemaphoreCreateMutex();
        InitializeNeckTools();
        xTaskCreate(ServoProbeTask, "servo_probe", 6144, this, 3, nullptr);

        // 5 s heartbeat: nudge a device that saved Wi-Fi credentials but stayed on
        // the provisioning screen.
        esp_timer_create_args_t wd_args = {
            .callback = WifiConfigWatchdog,
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "wifi_wd",
            .skip_unhandled_events = true,
        };
        esp_timer_handle_t wd = nullptr;
        if (esp_timer_create(&wd_args, &wd) == ESP_OK) {
            esp_timer_start_periodic(wd, 5 * 1000 * 1000);
        }
    }

    AudioCodec* GetAudioCodec() override {
        if (!audio_power_initialized_) {
            InitializeAudioPower();
            audio_power_initialized_ = true;
        }
        static BoxAudioCodec audio_codec(
            i2c_bus_, AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE, AUDIO_I2S_GPIO_MCLK,
            AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_GPIO_PA, AUDIO_CODEC_ES8311_ADDR, AUDIO_CODEC_ES7210_ADDR,
            AUDIO_INPUT_REFERENCE);
        return &audio_codec;
    }

    Display* GetDisplay() override { return display_; }

    Backlight* GetBacklight() override { return backlight_; }

    bool GetBatteryLevel(int& level, bool& charging, bool& discharging) override {
        if (!pmic_) {
            return false;
        }

        uint16_t voltage_mv = 0;
        if (pmic_->readVbat(&voltage_mv) != M5PM1_OK) {
            return false;
        }

        const int charge_state = ioe_.digitalRead(IOE1_PIN_CHARGE_STATE);
        if (charge_state < 0) {
            return false;
        }
        charging = charge_state == LOW;

        m5pm1_pwr_src_t power_source = M5PM1_PWR_SRC_UNKNOWN;
        if (pmic_->getPowerSource(&power_source) == M5PM1_OK) {
            discharging = power_source == M5PM1_PWR_SRC_BAT;
        } else {
            discharging = !charging;
        }

        level = BatteryLevelFromVoltage(voltage_mv);
        ESP_LOGD(TAG, "Battery: %d%% (%u mV), charging=%s, discharging=%s", level, voltage_mv,
                 charging ? "yes" : "no", discharging ? "yes" : "no");
        return true;
    }
};

void M5StackCoreP4XBoard::RunServoProbe() {
    // ---- base IO expander, PY32 @ 0x6F ----
    // Shares SDA=11/SCL=9 with the on-board chips and gates servo power on IO1.
    i2c_device_config_t py_cfg = {};
    py_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    py_cfg.device_address = 0x6F;
    py_cfg.scl_speed_hz = 100000;

    i2c_master_dev_handle_t py32 = nullptr;
    bool py_ok = false;
    uint8_t py_out = 0;

    auto py_wr = [&](uint8_t reg, uint8_t val) -> bool {
        if (!py_ok) {
            return false;
        }
        uint8_t buf[2] = {reg, val};
        return i2c_master_transmit(py32, buf, 2, 100) == ESP_OK;
    };
    auto py_rd = [&](uint8_t reg) -> int {
        if (!py_ok) {
            return -1;
        }
        uint8_t v = 0;
        return (i2c_master_transmit_receive(py32, &reg, 1, &v, 1, 100) == ESP_OK) ? v : -1;
    };

    py_ok = false;
    for (int attempt = 0; attempt < 4 && !py_ok; attempt++) {
        py_ok = (i2c_master_bus_add_device(i2c_bus_, &py_cfg, &py32) == ESP_OK);
        if (!py_ok) {
            vTaskDelay(pdMS_TO_TICKS(400));
        }
    }
    if (!py_ok) {
        ESP_LOGW(TAG, "py32 not found on i2c");
    } else {
        // The base's PY32 boots together with the servos and comes up later than the ESP32.
        // A single early read of 0x00/0xFF is a slow chip, not a missing one, so poll it.
        int ver = -1;
        for (int i = 0; i < 40; i++) {
            ver = py_rd(0x02);
            if (ver > 0 && ver != 0xFF) {
                ESP_LOGI(TAG, "py32 ready after %d poll(s), ver=0x%02X", i + 1, ver);
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(150));
        }

        if (ver <= 0 || ver == 0xFF) {
            ESP_LOGW(TAG, "py32 never answered (last ver=%d)", ver);
            py_ok = false;
        } else {
            auto rd_or = [&](uint8_t reg, uint8_t def) -> uint8_t {
                const int v = py_rd(reg);
                return v < 0 ? def : static_cast<uint8_t>(v);
            };
            py_wr(0x03, static_cast<uint8_t>(rd_or(0x03, 0) | 0x01));  // pin 0 -> output
            py_wr(0x0B, static_cast<uint8_t>(rd_or(0x0B, 0) & ~0x01)); // no pull-down
            py_wr(0x09, static_cast<uint8_t>(rd_or(0x09, 0) | 0x01));  // pull-up on
            py_wr(0x05, static_cast<uint8_t>(rd_or(0x05, 0) | 0x01));  // VM EN high
            vTaskDelay(pdMS_TO_TICKS(300));
            const int o2 = py_rd(0x05);
            py_out = static_cast<uint8_t>(o2 & 0xFF);
            ESP_LOGI(TAG, "servo power: VM EN(pin0)=%d M_L=0x%02X O_L=0x%02X -> %s",
                     (o2 >= 0 && (o2 & 0x01)) ? 1 : 0, py_rd(0x03), o2,
                     (o2 >= 0 && (o2 & 0x01)) ? "LATCHED" : "DID NOT LATCH");
        }
    }

    // The servo MCU still needs about a second after VM rises before it answers anything.
    vTaskDelay(pdMS_TO_TICKS(800));

    // ---- fuel gauge, INA226 @ 0x41 ----
    i2c_device_config_t ina_cfg = {};
    ina_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    ina_cfg.device_address = 0x41;
    ina_cfg.scl_speed_hz = 100000;

    i2c_master_dev_handle_t ina = nullptr;
    const bool ina_ok = (i2c_master_bus_add_device(i2c_bus_, &ina_cfg, &ina) == ESP_OK);

    auto rd16 = [&](uint8_t reg) -> int {
        if (!ina_ok) {
            return -99999;
        }
        uint8_t b[2] = {0, 0};
        if (i2c_master_transmit_receive(ina, &reg, 1, b, 2, 100) != ESP_OK) {
            return -99999;
        }
        int v = (b[0] << 8) | b[1];
        if (v > 0x7FFF) {
            v -= 0x10000;
        }
        return v;
    };

    if (ina_ok) {
        const int vbus = rd16(0x02);  // 1.25 mV/LSB
        ESP_LOGI(TAG, "ina226 vbus=%d (%.2f V)", vbus, vbus * 0.00125f);

        // 2.5 uV/LSB across a 0.01 ohm shunt: a servo that is genuinely powered
        // makes a clear step here when VM_EN toggles.
        if (py_ok) {
            const int s_on1 = rd16(0x01);
            py_wr(0x05, static_cast<uint8_t>(py_out & ~0x01));
            vTaskDelay(pdMS_TO_TICKS(600));
            const int s_off = rd16(0x01);
            py_wr(0x05, static_cast<uint8_t>(py_out | 0x01));
            vTaskDelay(pdMS_TO_TICKS(600));
            const int s_on2 = rd16(0x01);
            ESP_LOGI(TAG, "ina226 shunt on=%d off=%d on=%d", s_on1, s_off, s_on2);
        }
    } else {
        ESP_LOGW(TAG, "ina226 not found");
    }

    if (!servo_.Begin()) {
        ESP_LOGW(TAG, "servo bus init failed");
        return;
    }
    servo_.SetTxPin(39);   // M5-Bus pin 21
    servo_.SetRxPin(12);   // M5-Bus pin 22, confirmed working as UART RX on this board
    servo_.SetBaud(1000000);

    // Never trust "I sent a frame" as success: an unpowered bus swallows writes silently.
    // INST_PING is the only frame that produces an answer, so retry it for ~1.5 s.
    bool alive = false;
    int ping_id = 0;
    for (int round = 0; round < 6 && !alive; round++) {
        if (py_ok) {
            py_wr(0x05, static_cast<uint8_t>(py_out | 0x01));  // keep VM EN asserted
        }
        alive = servo_.Ping(StackChanServo::kYawId) || servo_.Ping(StackChanServo::kPitchId);
        if (!alive) {
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
    if (alive) {
        ping_id = servo_.Ping(StackChanServo::kYawId) ? StackChanServo::kYawId
                                                       : StackChanServo::kPitchId;
        ESP_LOGI(TAG, "servo answered PING (id=%d)", ping_id);
    } else {
        ESP_LOGW(TAG, "no servo answered PING: VM missing or bus not reaching the servos");
        if (py_ok) {
            i2c_master_bus_rm_device(py32);
        }
        return;
    }

    // Torque per ID, never broadcast: one raw value applied to both axes leaves yaw 55 deg off.
    servo_.WriteByte(StackChanServo::kYawId, 40, 1);
    servo_.WriteByte(StackChanServo::kPitchId, 40, 1);
    vTaskDelay(pdMS_TO_TICKS(30));
    neck_torque_ = true;

    // Visible self-test, then home. A move of 4 raw steps proves nothing to a human eye, so the
    // boot sequence sweeps wide enough to see and reads the position back after each leg.
    // yaw zero 460, pitch zero 620, 3.2 raw per degree.
    auto leg = [&](const char* what, int id, int raw, int wait_ms) {
        ESP_LOGW(TAG, ">>> %s", what);
        servo_.WritePosRaw(id, raw, 800, 0);
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
        ESP_LOGI(TAG, ">>> %s -> present=%d", what, servo_.ReadWord(id, 56));
    };

    leg("yaw left 40deg", StackChanServo::kYawId, 460 - 128, 1300);
    leg("yaw right 40deg", StackChanServo::kYawId, 460 + 128, 1800);
    leg("yaw centre", StackChanServo::kYawId, 460, 1300);
    leg("pitch up 60deg", StackChanServo::kPitchId, 620 + 192, 1300);
    leg("pitch level 5deg", StackChanServo::kPitchId, 636, 1300);

    ESP_LOGW(TAG, ">>> self test done");

    // From here on the neck belongs to the model: tools read and write it directly.
    neck_ready_ = true;
    ESP_LOGI(TAG, "neck ready for MCP control (yaw 0 pitch 5)");

    // Idle companion takes over whenever no command is pending.
    idle_t0_ms_ = (uint32_t)(esp_timer_get_time() / 1000);
    idle_next_glance_ms_ = idle_t0_ms_ + 3000;
    esp_timer_create_args_t idle_args = {
        .callback = IdleNeckTimer,
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "neck_idle",
        .skip_unhandled_events = true,
    };
    if (esp_timer_create(&idle_args, &idle_timer_) == ESP_OK &&
        esp_timer_start_periodic(idle_timer_, 80 * 1000) == ESP_OK) {
        ESP_LOGI(TAG, "idle neck motion armed (breath 6.6 s / glance 12-23 deg)");
    } else {
        ESP_LOGE(TAG, "idle neck timer could not be started");
    }

    if (py_ok) {
        i2c_master_bus_rm_device(py32);
    }
}

static void ServoProbeTask(void* arg) {
    auto* board = static_cast<M5StackCoreP4XBoard*>(arg);
    // Run early: i2c_master_bus_add_device() for PY32/INA226 also allocates, and
    // once the Wi-Fi stack + MQTT + AFE models are up those allocations fail too.
    vTaskDelay(pdMS_TO_TICKS(3000));
    // One failed bring-up used to mean "head never moves until the next reboot": the base
    // PY32 can still be booting while we poll, and VM_EN is only latched inside the probe.
    // Give it a few attempts before giving up for this boot.
    for (int attempt = 1; attempt <= 4; attempt++) {
        ESP_LOGI(TAG, "servo probe: begin (attempt %d/4)", attempt);
        board->RunServoProbe();
        if (board->IsNeckReady()) {
            break;
        }
        ESP_LOGW(TAG, "servo probe attempt %d failed, retrying in 2 s", attempt);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    if (!board->IsNeckReady()) {
        ESP_LOGE(TAG, "servo bring-up failed after 4 attempts; neck stays disabled this boot");
    }
    vTaskDelete(nullptr);
}

// ---------------------------------------------------------------------------
// Idle companion: breathing + glancing
// ---------------------------------------------------------------------------
// Everything here is deliberately small and slow:
//   * pitch  : 6.6 s sine, +-3 deg around 8 deg. It reads as breathing.
//   * yaw    : every 4.5-9.5 s the head glances 12-23 deg to one side, holds for
//              about 1.6 s, then drifts back to straight ahead.
//   * writes : at most one frame per 120 ms and only when the target actually
//              moved 2 raw steps (~0.6 deg), so the bus stays quiet at rest and
//              the servo's own GOAL_TIME does the smoothing in between.
// A model/tool move silences the sway for 4 s, so "look at me" sticks.
void M5StackCoreP4XBoard::StepIdleNeck() {
    constexpr int kPitchBase = 8;
    constexpr float kBreathAmpDeg = 3.0f;
    constexpr uint32_t kBreathMs = 6600;
    constexpr uint32_t kQuietAfterCmdUs = 4000 * 1000;

    if (!neck_ready_) {
        return;
    }

    const uint32_t now_us = (uint32_t)esp_timer_get_time();
    const uint32_t now = now_us / 1000;

    // The companion only "comes out" when the device is not in the middle of a
    // conversation: while connecting / listening / speaking the neck is left alone.
    const DeviceState state = Application::GetInstance().GetDeviceState();
    const bool quiet_state = (state == kDeviceStateIdle || state == kDeviceStateStarting ||
                              state == kDeviceStateActivating ||
                              state == kDeviceStateWifiConfiguring ||
                              state == kDeviceStateUnknown);
    if (!quiet_state) {
        return;
    }

    // The model owns the head right after a command; stay out of the way.
    if (now_us - last_neck_cmd_us_ < kQuietAfterCmdUs) {
        idle_yaw_target_ = 0.0f;
        idle_yaw_deg_ = 0.0f;
        return;
    }

    // Face dozed off (no interaction for 120 s): stop the glances and let the head bow.
    const bool sleeping = FaceSleeping();
    if (sleeping) {
        idle_yaw_target_ = 0.0f;
        idle_next_glance_ms_ = now + 3000;
    } else if (now >= idle_next_glance_ms_) {
        idle_next_glance_ms_ = now + 4500 + (uint32_t)(rand() % 5000);
        const int dir = (rand() % 2) ? 1 : -1;
        idle_yaw_target_ = (float)(dir * (12 + rand() % 12));  // 12..23 deg
        idle_glance_until_ms_ = now + 1600;
    }
    if (!sleeping && now > idle_glance_until_ms_) {
        idle_yaw_target_ = 0.0f;
    }
    idle_yaw_deg_ += (idle_yaw_target_ - idle_yaw_deg_) * 0.12f;

    const float phase =
        (float)((now - idle_t0_ms_) % kBreathMs) * (6.2831853f / (float)kBreathMs);
    const int pitch_deg =
        sleeping ? 5 : (kPitchBase + (int)lroundf(sinf(phase) * kBreathAmpDeg));

    const int yaw_raw = RawFromDeg((int)lroundf(idle_yaw_deg_), StackChanServo::kYawZero);
    const int pitch_raw = RawFromDeg(pitch_deg, StackChanServo::kPitchZero);

    if (now - idle_last_write_ms_ < 120) {
        return;
    }
    const bool yaw_moved = abs(yaw_raw - idle_last_yaw_raw_) >= 2;
    if (!yaw_moved && abs(pitch_raw - idle_last_pitch_raw_) < 2) {
        return;
    }

    LockServo();
    // 500 ms goal time: consecutive targets overlap, which is what makes the
    // motion look continuous instead of stepped.
    if (yaw_moved) {
        servo_.WritePosRaw(StackChanServo::kYawId, yaw_raw, 500, 0);
    }
    servo_.WritePosRaw(StackChanServo::kPitchId, pitch_raw, 500, 0);
    UnlockServo();

    idle_last_yaw_raw_ = yaw_raw;
    idle_last_pitch_raw_ = pitch_raw;
    idle_last_write_ms_ = now;

    // Low-rate breadcrumb so "is it actually idling?" can be answered from the
    // serial log without a scope on the servo bus.
    if (now - idle_last_log_ms_ > 10000) {
        idle_last_log_ms_ = now;
        ESP_LOGI(TAG, "idle sway: yaw %.1f deg (raw %d) pitch %d deg (raw %d)", idle_yaw_deg_,
                 yaw_raw, pitch_deg, pitch_raw);
    }
}

static void IdleNeckTimer(void* arg) {
    static_cast<M5StackCoreP4XBoard*>(arg)->StepIdleNeck();
}

DECLARE_BOARD(M5StackCoreP4XBoard);
