#pragma once
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "../logging/Logger.h"
#include "Sequencer.h"
#include "Tmc2300.h"

// Drives the vibration motor through the TMC2300 (docs/vibration.md,
// "Ansteuerung"). The chip sleeps (VIO low, < 1 uA) between patterns. A
// pattern wakes it: VIO high, the registers for voltage mode on coil A,
// the sine table turned to coil A's peak; then PWM_OFS sets the motor
// voltage pulse by pulse, scaled to VSYS. 1.5 s after the last pattern the
// chip goes back to sleep, which resets its registers.
//
// A task of its own plays the patterns and owns the UART (Serial1 in
// one-wire mode on the UART pin). The caller hands patterns over through a
// queue and never waits.
namespace vibration {

// The chip's UART: Serial1 with RX and TX on one pin (open drain, the board
// pulls the line up to VIO).
class UartBus : public tmc::Bus {
   public:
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
    static constexpr uint32_t kEchoSettleUs = 300;
    HardwareSerial& _s;
};

class VibrationDriver {
   public:
    struct Status {
        bool found = false;    // the chip answered with its version at start
        uint8_t version = 0;   // IOIN bits 31-24, 0 = no answer
        bool readsOk = false;  // the last wake read the chip back
        uint8_t ifcnt = 0;     // writes the chip took since its reset (last wake)
        uint16_t mscnt = 0;    // where the turn of the sine table ended (last wake)
        uint16_t amp = 1000;   // coil A's share of full scale there, permille
        uint32_t wakes = 0;
    };

    static constexpr uint32_t kBaud = 115200;
    static constexpr uint32_t kVioSettleMs = 5;       // R46/C79 1 ms, chip start 0.5 ms
    static constexpr uint32_t kStayAwakeMs = 1500;    // after the last pattern
    static constexpr uint16_t kVsysUnknownMv = 4600;  // no reading: assume the highest VSYS

    // VIO low (the chip sleeps) and the UART pin an input without pull: at
    // the start of setup(). VIO from before a reset or held through deep
    // sleep stays low; begin() releases the hold.
    static void standbyPins(int8_t vio, int8_t uart) {
        if (vio < 0 || uart < 0) return;
        gpio_config_t in = {};
        in.pin_bit_mask = 1ULL << uart;
        in.mode = GPIO_MODE_INPUT;
        gpio_config(&in);
        gpio_config_t out = {};
        out.pin_bit_mask = 1ULL << vio;
        out.mode = GPIO_MODE_OUTPUT;
        gpio_config(&out);
        gpio_set_level((gpio_num_t)vio, 0);
    }

    // Right before deep sleep: the chip sleeps and VIO stays low through the
    // sleep and the next boot.
    static void holdStandby(int8_t vio) {
        if (vio < 0) return;
        if (_self && _self->_task) vTaskSuspend(_self->_task);
        gpio_set_level((gpio_num_t)vio, 0);
        gpio_hold_en((gpio_num_t)vio);
    }

    // Wakes the chip once to read its version, puts it back to sleep and
    // starts the task. False if the task could not start; found() tells
    // whether the chip answered.
    bool begin(int8_t vio, int8_t uart) {
        if (vio < 0 || uart < 0) return false;
        _vio = vio;
        _uart = uart;
        gpio_set_level((gpio_num_t)_vio, 0);
        gpio_hold_dis((gpio_num_t)_vio);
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

    // The motor stops now and the task writes nothing more: esp_restart()
    // calls it. VIO low resets the chip.
    static void silence() {
        if (!_self) return;
        if (_self->_task) vTaskSuspend(_self->_task);
        gpio_set_level((gpio_num_t)_self->_vio, 0);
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

    static inline VibrationDriver* _self = nullptr;  // for silence() and holdStandby()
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
                    if (!_awake) _wake();
                    _seq.start(c.play, millis());
                } else if (c.tag == 0) {
                    _seq.stop();
                } else {
                    _seq.stop(c.tag);
                }
            }
            now = millis();
            uint16_t mv = _seq.at(now);
            if (_awake) _apply(mv);
            if (_seq.active(now))
                _idleSince = now;
            else if (_awake && now - _idleSince >= kStayAwakeMs)
                _sleep();
        }
    }

    // The motor voltage mv now, scaled to VSYS and coil A's share.
    void _apply(uint16_t mv) {
        uint16_t vs = _vsys ? _vsys : kVsysUnknownMv;
        uint8_t ofs = tmc::pwmOfs(mv, vs, _amp);
        if (ofs == _ofs) return;
        _chip.write(tmc::kPwmconf, tmc::pwmconf(ofs));
        _ofs = ofs;
    }

    // VIO high and the UART up; the chip starts with its reset values.
    void _powerUp() {
        gpio_set_level((gpio_num_t)_vio, 1);
        vTaskDelay(pdMS_TO_TICKS(kVioSettleMs));
        Serial1.begin(kBaud, SERIAL_8N1, _uart, _uart);
    }

    // The motor off, the UART down, VIO low: the chip sleeps.
    void _sleep() {
        if (_ofs != 0) _chip.write(tmc::kPwmconf, tmc::pwmconf(0));
        _ofs = 0;
        Serial1.end();
        gpio_config_t in = {};
        in.pin_bit_mask = 1ULL << _uart;
        in.mode = GPIO_MODE_INPUT;  // no pull: the line falls with VIO
        gpio_config(&in);
        gpio_set_level((gpio_num_t)_vio, 0);
        _awake = false;
    }

    // Wakes the chip for a pattern: voltage mode with the motor off, then the
    // sine table turned to coil A's peak.
    void _wake() {
        _powerUp();
        _chip.write(tmc::kIholdIrun, tmc::kIholdIrunValue);
        _chip.write(tmc::kChopconf, tmc::kChopconfValue);
        _chip.write(tmc::kPwmconf, tmc::pwmconf(0));
        _ofs = 0;
        uint16_t mscnt = tmc::kTurnTarget;
        bool reads = _turn(0, tmc::kTurnTarget, mscnt);
        uint32_t ifcnt = 0;
        reads = reads && _chip.read(tmc::kIfcnt, ifcnt);
        _amp = reads ? tmc::ampPermille(mscnt) : 1000;
        _awake = true;
        _idleSince = millis();
        portENTER_CRITICAL(&_mux);
        _status.readsOk = reads;
        _status.ifcnt = (uint8_t)ifcnt;
        _status.mscnt = mscnt;
        _status.amp = _amp;
        _status.wakes++;
        portEXIT_CRITICAL(&_mux);
    }

    // Moves the sine table from `from` by `by` microsteps at the nominal
    // rate, then reads where it ended; one correction toward the nearest
    // peak (tmc::turnFix). False if the chip could not be read (mscnt is
    // then the nominal end).
    bool _turn(uint16_t from, uint16_t by, uint16_t& mscnt) {
        uint32_t us = _move(tmc::kTurnVactual, tmc::kTurnMs);
        uint32_t v = 0;
        if (!_chip.read(tmc::kMscnt, v)) {
            mscnt = (uint16_t)((from + by) & 1023);
            return false;
        }
        mscnt = (uint16_t)(v & 1023);
        tmc::TurnFix fix;
        if (!tmc::turnFix(from, mscnt, us, fix)) return true;
        _move(fix.vactual, fix.ms);
        if (!_chip.read(tmc::kMscnt, v)) return false;
        mscnt = (uint16_t)(v & 1023);
        return true;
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
