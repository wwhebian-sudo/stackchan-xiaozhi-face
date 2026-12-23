#include "stackchan_servo.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include <driver/gpio.h>

#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* kTag = "StackChanServo";

// M5-Bus pin 21/22 on CoreP4X: pin 21 = GPIO39, pin 22 = LPG12.
//
// LPG12 sits in the LP domain and cannot be routed to a HP UART RX: a scan with
// TX on GPIO39 showed 0 bytes received there while receiving our own packets
// perfectly when RX was also GPIO39. The base shorts pins 21 and 22 onto the
// single half-duplex servo line, so RX is tied back to GPIO39 as well and the
// echo of every request is filtered out in WaitResponse().
static constexpr int kServoTxPin = 39;
static constexpr int kServoRxPin = 39;
static constexpr int kServoBaud = 1000000;
static constexpr int kServoBufSize = 256;

namespace {

constexpr uint8_t kCmdRead = 0x02;
constexpr uint8_t kCmdWrite = 0x03;

constexpr uint8_t kAddrGoalPosL = 42;
constexpr uint8_t kAddrPresentPosL = 56;
constexpr uint8_t kAddrPresentVoltage = 62;
constexpr uint8_t kAddrPresentTemp = 63;

uint8_t Checksum(const uint8_t* p, int n) {
    uint16_t sum = 0;
    for (int i = 0; i < n; i++) {
        sum += p[i];
    }
    return static_cast<uint8_t>(~(sum & 0xFF));
}

int ClampRaw(int raw) { return raw < 0 ? 0 : (raw > 1000 ? 1000 : raw); }

}  // namespace

bool StackChanServo::Begin() {
    if (ready_) {
        return true;
    }

    uart_config_t cfg = {};
    cfg.baud_rate = kServoBaud;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;

    esp_err_t err = uart_driver_install(port_, kServoBufSize, kServoBufSize, 0, nullptr, 0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "uart_driver_install failed: %s", esp_err_to_name(err));
        return false;
    }

    err = uart_param_config(port_, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "uart_param_config failed: %s", esp_err_to_name(err));
        return false;
    }

    err = uart_set_pin(port_, tx_pin_, rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "uart_set_pin failed: %s", esp_err_to_name(err));
        return false;
    }

    // The bus is shared with the servos' own replies: start clean.
    uart_flush_input(port_);
    ready_ = true;
    ESP_LOGI(kTag, "servo bus ready: UART%d %d baud, TX=%d RX=%d", (int)port_, kServoBaud,
             tx_pin_, rx_pin_);
    return true;
}

void StackChanServo::DriveBus() {
    gpio_set_direction(static_cast<gpio_num_t>(tx_pin_), GPIO_MODE_OUTPUT);
}

void StackChanServo::ReleaseBus() {
    gpio_set_direction(static_cast<gpio_num_t>(tx_pin_), GPIO_MODE_INPUT);
}

bool StackChanServo::SetTxPin(int pin) {
    if (!ready_ && !Begin()) {
        return false;
    }
    uart_wait_tx_done(port_, pdMS_TO_TICKS(50));
    if (pin == tx_pin_) {
        return true;
    }
    esp_err_t err = uart_set_pin(port_, pin, rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "cannot route UART TX to GPIO%d: %s", pin, esp_err_to_name(err));
        return false;
    }
    tx_pin_ = pin;
    uart_flush_input(port_);
    return true;
}

bool StackChanServo::SetRxPin(int pin) {
    if (!ready_ && !Begin()) {
        return false;
    }
    uart_wait_tx_done(port_, pdMS_TO_TICKS(50));
    if (pin == rx_pin_) {
        return true;
    }
    esp_err_t err = uart_set_pin(port_, tx_pin_, pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "cannot route UART RX to GPIO%d, keeping RX=%d: %s", pin, rx_pin_,
                 esp_err_to_name(err));
        return false;
    }
    rx_pin_ = pin;
    uart_flush_input(port_);
    return true;
}

bool StackChanServo::Ping(int id) {
    if (!ready_ && !Begin()) {
        return false;
    }
    uint8_t f[6] = {0xFF, 0xFF, static_cast<uint8_t>(id), 0x02, 0x01, 0};
    f[5] = static_cast<uint8_t>(~(f[2] + f[3] + f[4]));

    uart_flush_input(port_);
    uart_write_bytes(port_, f, sizeof(f));
    uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

    // Read the raw line here instead of going through WaitResponse: that helper returns the
    // length of the data *payload* (0 for a ping), so parsing its return value as a buffer
    // length meant the answer was never looked at.
    uint8_t buf[48] = {};
    int len = 0;
    const int64_t t0 = esp_timer_get_time() / 1000;
    while ((esp_timer_get_time() / 1000) - t0 < 40 && len < static_cast<int>(sizeof(buf))) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(port_, &avail) == ESP_OK && avail > 0) {
            const int room = static_cast<int>(sizeof(buf)) - len;
            const int want = (static_cast<int>(avail) < room) ? static_cast<int>(avail) : room;
            const int got = uart_read_bytes(port_, buf + len, want, pdMS_TO_TICKS(5));
            if (got > 0) {
                len += got;
            }
        }
    }

    char hex[160] = {};
    int p = 0;
    for (int i = 0; i < len && p < static_cast<int>(sizeof(hex)) - 4; i++) {
        p += snprintf(hex + p, sizeof(hex) - p, "%02X ", buf[i]);
    }
    ESP_LOGI(kTag, "ping id=%d rx=%d: %s", id, len, len ? hex : "(nothing)");

    for (int i = 0; i + 5 < len; i++) {
        if (buf[i] != 0xFF || buf[i + 1] != 0xFF || buf[i + 2] != static_cast<uint8_t>(id) ||
            buf[i + 3] != 0x02) {
            continue;
        }
        // Our own frame bouncing back over the half-duplex line has the instruction byte here
        // and our exact checksum; a real status packet has the error code instead.
        if (buf[i + 4] == 0x01 && buf[i + 5] == f[5]) {
            continue;
        }
        if (buf[i + 5] == static_cast<uint8_t>(~(buf[i + 2] + buf[i + 3] + buf[i + 4]))) {
            return true;
        }
    }
    return false;
}

bool StackChanServo::SetBaud(int baud) {
    if (!ready_ && !Begin()) {
        return false;
    }
    uart_wait_tx_done(port_, pdMS_TO_TICKS(50));
    esp_err_t err = uart_set_baudrate(port_, baud);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "cannot set %d baud: %s", baud, esp_err_to_name(err));
        return false;
    }
    uart_flush_input(port_);
    return true;
}

void StackChanServo::BitBangFrame(int pin, std::initializer_list<uint8_t> bytes) {
    BitBangFrame(pin, bytes.begin(), static_cast<int>(bytes.size()));
}

void StackChanServo::BitBangFrame(int pin, const uint8_t* bytes, int n) {
    const auto gp = static_cast<gpio_num_t>(pin);
    constexpr int kBitUs = 1;  // 1 Mbps

    gpio_set_direction(gp, GPIO_MODE_OUTPUT);
    gpio_set_level(gp, 1);
    esp_rom_delay_us(50);

    for (int idx = 0; idx < n; idx++) {
        const uint8_t b = bytes[idx];
        gpio_set_level(gp, 0);  // start bit
        esp_rom_delay_us(kBitUs);
        for (int k = 0; k < 8; k++) {
            gpio_set_level(gp, (b >> k) & 1);
            esp_rom_delay_us(kBitUs);
        }
        gpio_set_level(gp, 1);  // stop bit
        esp_rom_delay_us(kBitUs);
    }
    gpio_set_level(gp, 1);
}

int StackChanServo::WaitResponse(int id, uint8_t* out, int cap, int wait_ms) {    uint8_t buf[64];
    int len = 0;
    const int64_t start_ms = esp_timer_get_time() / 1000;

    while ((esp_timer_get_time() / 1000) - start_ms < wait_ms) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(port_, &avail) == ESP_OK && avail > 0) {
            int want = static_cast<int>(avail);
            if (len + want > static_cast<int>(sizeof(buf))) {
                want = static_cast<int>(sizeof(buf)) - len;
            }
            if (want > 0) {
                int got = uart_read_bytes(port_, buf + len, want, pdMS_TO_TICKS(5));
                if (got > 0) {
                    len += got;
                }
            }
        }

        for (int i = 0; i + 6 <= len; i++) {
            if (buf[i] != 0xFF || buf[i + 1] != 0xFF || buf[i + 2] != static_cast<uint8_t>(id)) {
                continue;
            }
            const int plen = buf[i + 3];
            const int total = 4 + plen;  // FF FF ID LEN ERR ... CHK
            if (plen < 2 || plen > 20 || i + total > len) {
                continue;
            }
            // Echo of our own request carries the command byte here (0x02/0x03),
            // a real status packet carries the error code (0x00).
            if (buf[i + 4] != 0x00) {
                continue;
            }
            if (Checksum(&buf[i + 2], plen + 1) != buf[i + total - 1]) {
                continue;
            }
            int data_len = plen - 2;
            if (data_len > cap) {
                data_len = cap;
            }
            if (out != nullptr && data_len > 0) {
                memcpy(out, &buf[i + 5], data_len);
            }
            return data_len;
        }

        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return -1;
}

int StackChanServo::ReadWord(int id, uint8_t addr) {
    if (!ready_) {
        return -1;
    }
    uint8_t pkt[8] = {0xFF, 0xFF, static_cast<uint8_t>(id), 0x04, kCmdRead, addr, 0x02, 0x00};
    pkt[7] = Checksum(&pkt[2], 5);

    uart_flush_input(port_);
    uart_write_bytes(port_, pkt, sizeof(pkt));
    uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

    // No manual bus release: the base drives TX_EN from the UART itself through its
    // SN74LVC1G126/125 pair, and poking GPIO direction here would detach the pin from
    // the UART's GPIO-matrix output for every later transmission.
    uint8_t data[4] = {};
    int n = WaitResponse(id, data, sizeof(data), 40);
    if (n < 2) {
        return -1;
    }
    return (data[0] << 8) | data[1];  // SCSCL is big-endian
}

int StackChanServo::ReadByte(int id, uint8_t addr) {
    if (!ready_) {
        return -1;
    }
    uint8_t pkt[8] = {0xFF, 0xFF, static_cast<uint8_t>(id), 0x04, kCmdRead, addr, 0x01, 0x00};
    pkt[7] = Checksum(&pkt[2], 5);

    uart_flush_input(port_);
    uart_write_bytes(port_, pkt, sizeof(pkt));
    uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

    uint8_t data[2] = {};
    int n = WaitResponse(id, data, sizeof(data), 40);
    if (n < 1) {
        return -1;
    }
    return data[0];
}

bool StackChanServo::WriteByte(int id, uint8_t addr, uint8_t value) {
    if (!ready_) {
        return false;
    }
    uint8_t pkt[8] = {0xFF, 0xFF, static_cast<uint8_t>(id), 0x04, kCmdWrite, addr, value, 0x00};
    pkt[7] = Checksum(&pkt[2], 5);

    uart_flush_input(port_);
    uart_write_bytes(port_, pkt, sizeof(pkt));
    uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

    uint8_t dummy[2];
    WaitResponse(id, dummy, sizeof(dummy), 4);
    return true;
}

bool StackChanServo::WritePosRaw(int id, int raw, int time_ms, int speed) {
    if (!ready_) {
        return false;
    }
    raw = ClampRaw(raw);

    uint8_t pkt[13] = {0xFF,
                       0xFF,
                       static_cast<uint8_t>(id),
                       0x09,
                       kCmdWrite,
                       kAddrGoalPosL,
                       static_cast<uint8_t>((raw >> 8) & 0xFF),
                       static_cast<uint8_t>(raw & 0xFF),
                       static_cast<uint8_t>((time_ms >> 8) & 0xFF),
                       static_cast<uint8_t>(time_ms & 0xFF),
                       static_cast<uint8_t>(speed & 0xFF),
                       static_cast<uint8_t>((speed >> 8) & 0xFF),
                       0x00};
    pkt[12] = Checksum(&pkt[2], 10);

    uart_flush_input(port_);
    uart_write_bytes(port_, pkt, sizeof(pkt));
    uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

    // Drain the status packet so it cannot pollute the next transaction.
    uint8_t dummy[2];
    WaitResponse(id, dummy, sizeof(dummy), 4);
    return true;
}

bool StackChanServo::MoveYawDeg(float deg, int time_ms, int speed) {
    // Official StackChan scale: YawDegToPos(deg) = 460 + deg * 16 / 5, i.e. 3.2 raw per degree.
    const int raw = kYawZero + static_cast<int>(lroundf(deg * 16.0f / 5.0f));
    return WritePosRaw(kYawId, raw, time_ms, speed);
}

bool StackChanServo::MovePitchDeg(float deg, int time_ms, int speed) {
    // Pitch is the only axis with a mechanical stop, so the official firmware clamps it to
    // 5..85 deg (SAFE_PITCH_MIN / SAFE_PITCH_MAX) at every entry point. Same guard here.
    if (deg < 5.0f) {
        deg = 5.0f;
    }
    if (deg > 85.0f) {
        deg = 85.0f;
    }
    const int raw = kPitchZero + static_cast<int>(lroundf(deg * 16.0f / 5.0f));
    return WritePosRaw(kPitchId, raw, time_ms, speed);
}

bool StackChanServo::Probe(int id, int* pos, int* volt, int* temp) {
    if (!ready_ && !Begin()) {
        return false;
    }

    int raw_pos = ReadWord(id, kAddrPresentPosL);
    int voltage = ReadByte(id, kAddrPresentVoltage);
    int temperature = ReadByte(id, kAddrPresentTemp);

    if (pos != nullptr) {
        *pos = raw_pos;
    }
    if (volt != nullptr) {
        *volt = voltage;
    }
    if (temp != nullptr) {
        *temp = temperature;
    }
    return raw_pos >= 0;
}

void StackChanServo::ScanRx() {
    if (!ready_ && !Begin()) {
        return;
    }

    static const int kCandidates[] = {39, 12, 34, 23, 19, 17, 20, 21, 22};

    for (int rx : kCandidates) {
        esp_err_t err =
            uart_set_pin(port_, kServoTxPin, rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        if (err != ESP_OK) {
            ESP_LOGW(kTag, "scan rx=%d set_pin err=%s", rx, esp_err_to_name(err));
            continue;
        }
        uart_flush_input(port_);
        vTaskDelay(pdMS_TO_TICKS(2));

        int total_bytes = 0;
        int echo_hits = 0;   // our own request came back -> TX and RX are shorted
        int valid_hits = 0;  // ERR==0, checksum ok -> a servo really answered

        for (int attempt = 0; attempt < 3; attempt++) {
            uint8_t pkt[8] = {0xFF, 0xFF, 0x01, 0x04, kCmdRead, kAddrPresentPosL, 0x02, 0x00};
            pkt[7] = Checksum(&pkt[2], 5);
            uart_flush_input(port_);
            uart_write_bytes(port_, pkt, sizeof(pkt));
            uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

            uint8_t buf[64];
            int len = 0;
            const int64_t t0 = esp_timer_get_time() / 1000;
            while ((esp_timer_get_time() / 1000) - t0 < 8 && len < static_cast<int>(sizeof(buf))) {
                size_t avail = 0;
                uart_get_buffered_data_len(port_, &avail);
                if (avail > 0) {
                    int room = static_cast<int>(sizeof(buf)) - len;
                    int want = (static_cast<int>(avail) < room) ? static_cast<int>(avail) : room;
                    int got = uart_read_bytes(port_, buf + len, want, pdMS_TO_TICKS(3));
                    if (got > 0) {
                        len += got;
                    }
                } else {
                    vTaskDelay(pdMS_TO_TICKS(1));
                }
            }
            total_bytes += len;

            for (int i = 0; i + 6 <= len; i++) {
                if (buf[i] != 0xFF || buf[i + 1] != 0xFF || buf[i + 2] != 0x01) {
                    continue;
                }
                const int plen = buf[i + 3];
                const int total = 4 + plen;
                if (plen < 2 || plen > 20 || i + total > len) {
                    continue;
                }
                if (buf[i + 4] == kCmdRead || buf[i + 4] == kCmdWrite) {
                    echo_hits++;
                } else if (buf[i + 4] == 0x00) {
                    valid_hits++;
                }
            }
        }

        ESP_LOGI(kTag, "scan rx=%2d bytes=%d echo=%d valid=%d", rx, total_bytes, echo_hits,
                 valid_hits);
        vTaskDelay(pdMS_TO_TICKS(3));
    }

    uart_set_pin(port_, tx_pin_, rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_flush_input(port_);
    ESP_LOGI(kTag, "scan done, pins restored to TX=%d RX=%d", tx_pin_, rx_pin_);
}

void StackChanServo::RawDump(int id, uint8_t addr) {
    if (!ready_ && !Begin()) {
        return;
    }
    uint8_t pkt[8] = {0xFF, 0xFF, static_cast<uint8_t>(id), 0x04, kCmdRead, addr, 0x02, 0x00};
    pkt[7] = Checksum(&pkt[2], 5);

    uart_flush_input(port_);
    uart_write_bytes(port_, pkt, sizeof(pkt));
    uart_wait_tx_done(port_, pdMS_TO_TICKS(20));

    uint8_t buf[64] = {};
    int len = 0;
    const int64_t t0 = esp_timer_get_time() / 1000;
    while ((esp_timer_get_time() / 1000) - t0 < 50 && len < static_cast<int>(sizeof(buf))) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(port_, &avail) == ESP_OK && avail > 0) {
            int room = static_cast<int>(sizeof(buf)) - len;
            int want = (static_cast<int>(avail) < room) ? static_cast<int>(avail) : room;
            int got = uart_read_bytes(port_, buf + len, want, pdMS_TO_TICKS(2));
            if (got > 0) {
                len += got;
            }
        } else {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

    char hex[192] = {};
    int p = 0;
    for (int i = 0; i < len && p < static_cast<int>(sizeof(hex)) - 5; i++) {
        p += snprintf(hex + p, sizeof(hex) - p, "%02X ", buf[i]);
    }
    ESP_LOGI(kTag, "raw id=%2d bytes=%2d: %s", id, len, hex);
}

void StackChanServo::ScanIds() {
    if (!ready_ && !Begin()) {
        return;
    }
    // One read per candidate ID. A servo that answers anything at all shows up here,
    // which is what separates "wrong ID" from "nothing on this wire".
    for (int id = 1; id <= 12; id++) {
        RawDump(id, kAddrPresentPosL);
    }
}
