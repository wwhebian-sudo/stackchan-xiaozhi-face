#pragma once

#include <driver/uart.h>
#include <cstdint>
#include <initializer_list>

// Feetech SCS0009 (SCSCL protocol) driver for the official StackChan base.
//
// Important: the base does NOT proxy servo commands through its PY32 IO
// expander. The servo bus is wired straight through M5-Bus pins 21/22, which on
// CoreP4X land on GPIO39 (TX) and GPIO12 (RX). The PY32 only gates servo power
// and drives the RGB LEDs. Both servos sit on one 1 Mbps half-duplex TTL bus.
class StackChanServo {
public:
    static constexpr int kYawId = 1;       // horizontal, continuous 360 deg
    static constexpr int kPitchId = 2;     // vertical, ~90 deg travel
    static constexpr int kYawZero = 460;   // raw position of mechanical home
    static constexpr int kPitchZero = 620;

    bool Begin();

    // Move TX to another pin and rebind the UART, so a sweep can prove which M5-Bus
    // pin the base's servo line is actually on. Only HP-domain pins can carry UART TX.
    bool SetTxPin(int pin);

    // Move RX. The reference firmware runs TX=39 / RX=12 (M5-Bus 21/22) on this very
    // board, so GPIO12 does work as UART RX here and the replies are readable.
    bool SetRxPin(int pin);

    // SCSCL INST_PING (0x01). This is the only trustworthy "is the servo alive"
    // signal: a write-position frame is silent whether or not anyone heard it.
    bool Ping(int id);

    // Change line rate. The SCS0009 ships at 1 Mbps, but a base that was configured on
    // someone else's bench can be anywhere; sweeping is cheaper than assuming.
    bool SetBaud(int baud);

    // Drive raw SCS0009 bytes from a plain GPIO at 1 Mbps, bypassing the UART peripheral.
    // Diagnostic only: it proves whether the wire itself reaches the servos.
    void BitBangFrame(int pin, std::initializer_list<uint8_t> bytes);
    void BitBangFrame(int pin, const uint8_t* bytes, int n);

    // Read-only sanity check: fills whatever pointers are non-null.
    // Returns true when at least the position read succeeded.
    bool Probe(int id, int* pos, int* volt, int* temp);

    // Diagnostic: keeps TX on GPIO39 and walks a list of candidate RX pins,
    // reporting raw bytes / echo / valid status packets for each. Used once to
    // find out whether the LP-domain GPIO12 can actually serve as UART RX.
    void ScanRx();

    // One request, then everything that lands on the line for 50 ms, as hex.
    // Answers "is anything at all talking back" without guessing at framing.
    void RawDump(int id, uint8_t addr);

    // Sweeps IDs 1..12 with a read request, logging the first byte count that
    // came back for each, so an unfamiliar factory ID cannot hide the bus.
    void ScanIds();

    int ReadWord(int id, uint8_t addr);
    int ReadByte(int id, uint8_t addr);

    // raw is the servo's native 0..1000 position. time_ms = 0 means "as fast as
    // the servo allows", speed = 0 leaves the servo's own limit in place.
    bool WritePosRaw(int id, int raw, int time_ms, int speed);

    // Degrees relative to the calibrated zero position.
    bool MoveYawDeg(float deg, int time_ms = 0, int speed = 0);
    bool MovePitchDeg(float deg, int time_ms = 0, int speed = 0);

    bool WriteByte(int id, uint8_t addr, uint8_t value);

private:
    int WaitResponse(int id, uint8_t* out, int cap, int wait_ms);

    // The base shorts M5-Bus 21/22 onto one half-duplex servo line, so the pin
    // must stop driving right after a request or the servo's reply is crushed.
    void DriveBus();
    void ReleaseBus();

    uart_port_t port_ = UART_NUM_1;
    bool ready_ = false;
    int tx_pin_ = 39;
    int rx_pin_ = 12;
};
