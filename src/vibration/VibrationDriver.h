#pragma once
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "../logging/Logger.h"
#include "DriverStandby.h"
#include "Sequencer.h"
#include "Tmc2300.h"

// Drives the vibration motors through the TMC2300 (docs/vibration.md,
// "Drive"). The chip sleeps (VIO low, < 1 uA) between patterns. A
// pattern wakes it: VIO high, the registers for voltage mode, the sine
// table turned to the spot of the first pulse's coil; then PWM_OFS sets the
// motor voltage pulse by pulse, scaled to VSYS. A pulse on another coil
// turns the table with the motor off, in the pause before it; a pulse that
// brakes reverses the coil's polarity with half a turn. 1.5 s after the
// last pattern the chip goes back to sleep, which resets its registers.
//
// A task of its own plays the patterns and owns the UART (Serial1 in
// one-wire mode on the UART pin). The caller hands patterns over through a
// queue and never waits.
namespace vibration {

// The chip's UART: Serial1 with RX and TX on one pin (open drain, the board
// pulls the line up to VIO).
class UartBus : public tmc::Bus {
   public:
    static constexpr uint32_t kEchoSettleUs = 300;

    explicit UartBus(HardwareSerial& s) : _s(s) {}
    void send(const uint8_t* d, size_t n) override {
        _s.write(d, n);
        _s.flush();
        delayMicroseconds(kEchoSettleUs);  // the echo's last byte reaches the buffer
    }
    void drain() override {
        while (_s.available() > 0) _s.read();
    }
    size_t receive(uint8_t* d, size_t n, uint32_t timeoutMs) override {
        _s.setTimeout(timeoutMs);
        return _s.readBytes(d, n);
    }

   private:
    HardwareSerial& _s;
};

class VibrationDriver {
   public:
    struct Status {
        bool found = false;    // the chip answered with its version at start
        uint8_t version = 0;   // IOIN bits 31-24, 0 = no answer
        bool readsOk = false;  // the last wake read the chip back
        uint8_t ifcnt = 0;     // writes the chip took since its reset (last wake)
        uint16_t mscnt = 0;    // where the sine table stands (last wake or switch)
        uint16_t amp = 1000;   // the coil's share of full scale there, permille
        Coil coil = Coil::B;   // the coil the table stands at
        uint32_t wakes = 0;
    };

    static constexpr uint32_t kBaud = 115200;
    // A write from the start of its bytes to the end of the echo's settling
    // (UartBus::send): eight bytes of ten bits, then the settling.
    static constexpr uint32_t kWriteUs = 8u * 10u * 1000000u / kBaud + UartBus::kEchoSettleUs;
    static constexpr uint32_t kVioSettleMs = 5;       // R46/C79 1 ms, chip start 0.5 ms
    static constexpr uint32_t kStayAwakeMs = 1500;    // after the last pattern
    static constexpr uint16_t kVsysUnknownMv = 4600;  // no reading: assume the highest VSYS

    // Wakes the chip once to read its version, puts it back to sleep and
    // starts the task. False if the task could not start; found() tells
    // whether the chip answered. setup() has put the pins in standby
    // (holdStandby() in DriverStandby.h).
    bool begin(int8_t vio, int8_t uart) {
        if (vio < 0 || uart < 0) return false;
        _vio = vio;
        _uart = uart;
        _powerUp();
        uint32_t v = 0;
        bool ok = _chip.read(tmc::kIoin, v);
        _status.version = ok ? (uint8_t)(v >> 24) : 0;
        _status.found = ok && _status.version == tmc::kVersion;
        _sleep();
        _queue = xQueueCreate(kQueueLen, sizeof(Cmd));
        if (!_queue) return false;
        if (xTaskCreate(_taskFn, "vibration", kStack, this, kPriority, &_task) != pdPASS) {
            vQueueDelete(_queue);
            _queue = nullptr;
            return false;
        }
        _ready = true;
        _self = this;
        esp_register_shutdown_handler(silence);
        if (_status.found)
            Logger::i("[vibe] TMC2300 version 0x%02x on GPIO%d, VIO on GPIO%d", _status.version,
                      _uart, _vio);
        else
            Logger::w("[vibe] TMC2300 did not answer on GPIO%d: driving without reading back",
                      _uart);
        return true;
    }

    bool ready() const { return _ready; }
    bool found() const { return _status.found; }

    // Hands a pattern to the task (dropped if the queue is full).
    bool play(const Sequencer::Play& p) {
        Cmd c;
        c.kind = CmdKind::Play;
        c.play = p;
        return _post(c);
    }
    // Stops the running pattern if it carries tag (0 = whatever plays).
    bool stop(uint8_t tag = 0) {
        Cmd c;
        c.kind = CmdKind::Stop;
        c.tag = tag;
        return _post(c);
    }

    // VSYS in mV from the charger's ADC, 0 = no fresh reading.
    void setVsys(uint16_t mv) { _vsys = mv; }

    Status status() const {
        Status s;
        portENTER_CRITICAL(&_mux);
        s = _status;
        portEXIT_CRITICAL(&_mux);
        return s;
    }

    // The motor stops now, the task writes nothing more and the chip stays
    // in standby through the restart or the deep sleep that follows:
    // esp_restart() and the step before deep sleep call it. VIO low resets
    // the chip.
    static void silence() {
        if (!_self) return;
        if (_self->_task) vTaskSuspend(_self->_task);
        vibration::holdStandby(_self->_vio, _self->_uart);
    }

   private:
    static constexpr uint8_t kQueueLen = 4;
    static constexpr uint32_t kStack = 4096;
    static constexpr UBaseType_t kPriority = 3;  // above loop(): steady pulses

    enum class CmdKind : uint8_t { Play, Stop };
    struct Cmd {
        CmdKind kind;
        uint8_t tag;
        Sequencer::Play play;
    };

    static inline VibrationDriver* _self = nullptr;  // for silence()
    int8_t _vio = -1;
    int8_t _uart = -1;
    QueueHandle_t _queue = nullptr;
    TaskHandle_t _task = nullptr;
    bool _ready = false;
    volatile uint16_t _vsys = 0;
    mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    Status _status;
    // Task side.
    UartBus _bus{Serial1};
    tmc::Chip _chip{_bus};
    Sequencer _seq;
    bool _awake = false;
    uint8_t _ofs = 0;
    uint16_t _amp = 1000;
    Coil _coil = Coil::B;
    // The table's position, its direction and rate; direction and rate stay
    // through sleep.
    tmc::Table _table;
    uint32_t _flipped = 0;  // the pulse the last reversal was for
    uint32_t _idleSince = 0;

    bool _post(const Cmd& c) {
        if (!_ready) return false;
        return xQueueSend(_queue, &c, 0) == pdTRUE;
    }

    static void _taskFn(void* arg) { ((VibrationDriver*)arg)->_run(); }

    void _run() {
        Cmd c;
        for (;;) {
            uint32_t now = millis();
            TickType_t ticks = portMAX_DELAY;
            uint32_t wait = _seq.nextChangeMs(now);
            if (wait == 0 && _awake) {
                uint32_t idle = now - _idleSince;
                wait = idle >= kStayAwakeMs ? 1 : kStayAwakeMs - idle;
            }
            if (wait != 0) {
                ticks = pdMS_TO_TICKS(wait);
                if (ticks == 0) ticks = 1;
            }
            if (xQueueReceive(_queue, &c, ticks) == pdTRUE) {
                if (c.kind == CmdKind::Play) {
                    if (_seq.accepts(c.play, millis())) {
                        // The table is at the first pulse's coil before it
                        // starts, so its kick plays in full.
                        Coil first = Sequencer::firstCoil(c.play);
                        if (!_awake)
                            _wake(first);
                        else if (first != _coil)
                            _switchTo(first);
                        _seq.start(c.play, millis());
                    }
                } else if (c.tag == 0) {
                    _seq.stop();
                } else {
                    _seq.stop(c.tag);
                }
            }
            if (_awake) _follow();
            now = millis();
            uint16_t mv = _seq.at(now);
            if (_awake) _apply(mv);
            if (_seq.active(now))
                _idleSince = now;
            else if (_awake && now - _idleSince >= kStayAwakeMs)
                _sleep();
        }
    }

    // The motor voltage mv now, scaled to VSYS and the coil's share.
    void _apply(uint16_t mv) {
        uint16_t vs = _vsys ? _vsys : kVsysUnknownMv;
        uint8_t ofs = tmc::pwmOfs(mv, vs, _amp);
        if (ofs == _ofs) return;
        _chip.write(tmc::kPwmconf, tmc::pwmconf(ofs));
        _ofs = ofs;
    }

    // VIO free of its hold and high, the UART up; the chip starts with its
    // reset values.
    void _powerUp() {
        gpio_hold_dis((gpio_num_t)_vio);
        gpio_set_level((gpio_num_t)_vio, 1);
        vTaskDelay(pdMS_TO_TICKS(kVioSettleMs));
        Serial1.begin(kBaud, SERIAL_8N1, _uart, _uart);
    }

    // The motor off, the UART down, VIO low and held there: the chip sleeps,
    // also through a restart or a crash until setup() runs again.
    void _sleep() {
        if (_ofs != 0) _chip.write(tmc::kPwmconf, tmc::pwmconf(0));
        _ofs = 0;
        Serial1.end();
        vibration::holdStandby(_vio, _uart);
        _awake = false;
    }

    // Wakes the chip for a pattern: voltage mode with the motor off, then the
    // sine table turned to the spot of coil `first`. The table starts at 0,
    // coil A's peak.
    void _wake(Coil first) {
        _powerUp();
        _chip.write(tmc::kIholdIrun, tmc::kIholdIrunValue);
        _chip.write(tmc::kChopconf, tmc::kChopconfValue);
        _chip.write(tmc::kPwmconf, tmc::pwmconf(0));
        _ofs = 0;
        uint32_t v = 0;
        bool reads = _chip.read(tmc::kMscnt, v);
        _table.mscnt = reads ? (uint16_t)(v & 1023) : 0;
        reads = _turnTo(first) && reads;
        uint32_t ifcnt = 0;
        reads = reads && _chip.read(tmc::kIfcnt, ifcnt);
        _awake = true;
        _idleSince = millis();
        portENTER_CRITICAL(&_mux);
        _status.readsOk = reads;
        _status.ifcnt = (uint8_t)ifcnt;
        _status.wakes++;
        portEXIT_CRITICAL(&_mux);
        _publish();
    }

    // Puts the table where the pattern needs it now: at the spot of the
    // pulse's coil (in a pause, of the next pulse's), and half a turn on at
    // the start of a pulse that brakes.
    void _follow() {
        Sequencer::Spot s;
        if (!_seq.spotAt(millis(), s)) return;
        if (s.coil != _coil) {
            _switchTo(s.coil);
        } else if (s.flip && s.key != _flipped) {
            _flip();
        }
        if (s.flip) _flipped = s.key;
    }

    // Switches the motor voltage to coil c while awake: the motor off, then
    // the table turned to c's spot.
    void _switchTo(Coil c) {
        _apply(0);
        _turnTo(c);
        _publish();
    }

    // Turns the table to coil c's spot (tmc::turnTo). False if the chip
    // could not be read.
    bool _turnTo(Coil c) {
        bool reads = tmc::turnTo(
            _table, c, [this](int32_t vactual, uint32_t ms) { return _move(vactual, ms); },
            [this](uint32_t& v) { return _chip.read(tmc::kMscnt, v); });
        _coil = c;
        _amp = tmc::ampPermille(_table.mscnt, c);
        return reads;
    }

    // Reverses the polarity of the coil: the motor off, half a turn at
    // tmc::kFlipVactual timed in microseconds with the rate the last turn
    // showed, then MSCNT read back. Either way round lands on the same coil;
    // no correction, so the brake follows at once.
    void _flip() {
        _apply(0);
        uint32_t us = tmc::flipUs(_table.stepNs);
        uint32_t wait = us > kWriteUs ? us - kWriteUs : 0;
        uint16_t from = _table.mscnt;
        _chip.write(tmc::kVactual, (uint32_t)tmc::kFlipVactual & 0xFFFFFF);
        delayMicroseconds(wait);
        _chip.write(tmc::kVactual, 0);
        uint32_t v = 0;
        _table.mscnt = _chip.read(tmc::kMscnt, v) ? (uint16_t)(v & 1023)
                                                  : (uint16_t)((from + tmc::kFlipBy) & 1023);
        _amp = tmc::ampPermille(_table.mscnt, _coil);
        _publish();
    }

    // The table's position and share for status().
    void _publish() {
        portENTER_CRITICAL(&_mux);
        _status.mscnt = _table.mscnt;
        _status.amp = _amp;
        _status.coil = _coil;
        portEXIT_CRITICAL(&_mux);
    }

    // VACTUAL for about ms; returns the microseconds it really ran.
    uint32_t _move(int32_t vactual, uint32_t ms) {
        _chip.write(tmc::kVactual, (uint32_t)vactual & 0xFFFFFF);
        uint32_t t0 = micros();
        vTaskDelay(pdMS_TO_TICKS(ms) ? pdMS_TO_TICKS(ms) : 1);
        _chip.write(tmc::kVactual, 0);
        return micros() - t0;
    }
};

}  // namespace vibration
