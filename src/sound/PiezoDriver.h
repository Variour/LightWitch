#pragma once
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "../logging/Logger.h"
#include "Loudness.h"
#include "ToneSequencer.h"

// Drives the piezo between two pins with the LEDC (docs/sound.md, "Treiber").
//
// Both pins run one timer at the tone's pitch. Pin P is high for `w` ticks
// from the start of each period, pin N for `w` ticks from its middle; the
// piezo sees +3.3 V, then 0, then -3.3 V, then 0: no DC, no even harmonics,
// and the loudness follows w (Loudness.h). w = 0 leaves both pins low.
//
// A task of its own plays the sounds, so glides and rests keep their timing
// while loop() renders LEDs or handles the radio. The caller hands sounds
// over through a queue and never waits.
//
// A restart resets the CPU but not the LEDC: a tone that sounds at that
// moment goes on until begin() runs again. begin() registers silence() for
// esp_restart(), and setup() calls quietPins() first thing for the other
// resets (panic, watchdog).
namespace sound {

class PiezoDriver {
   public:
    // Both pins low as plain GPIO outputs: ends a tone the LEDC still drives
    // from before a reset. Call at the start of setup(); begin() takes the
    // pins over again.
    static void quietPins(int8_t pinP, int8_t pinN) {
        if (pinP < 0 || pinN < 0) return;
        gpio_config_t g = {};
        g.pin_bit_mask = (1ULL << pinP) | (1ULL << pinN);
        g.mode = GPIO_MODE_OUTPUT;
        gpio_config(&g);
        gpio_set_level((gpio_num_t)pinP, 0);
        gpio_set_level((gpio_num_t)pinN, 0);
    }

    // Starts the timer, both channels and the task. False if a step fails;
    // the driver then stays silent.
    bool begin(int8_t pinP, int8_t pinN, uint8_t volume) {
        if (pinP < 0 || pinN < 0) return false;
        _volume = volume > kVolumeMax ? kVolumeMax : volume;
        ledc_timer_config_t t = {};
        t.speed_mode = kMode;
        t.duty_resolution = LEDC_TIMER_10_BIT;
        t.timer_num = kTimer;
        t.freq_hz = 4000;
        t.clk_cfg = LEDC_AUTO_CLK;
        if (ledc_timer_config(&t) != ESP_OK) {
            Logger::e("[sound] LEDC timer failed");
            return false;
        }
        const int8_t pins[2] = {pinP, pinN};
        const ledc_channel_t chans[2] = {kChanP, kChanN};
        for (uint8_t i = 0; i < 2; i++) {
            ledc_channel_config_t c = {};
            c.gpio_num = pins[i];
            c.speed_mode = kMode;
            c.channel = chans[i];
            c.intr_type = LEDC_INTR_DISABLE;
            c.timer_sel = kTimer;
            c.duty = 0;
            c.hpoint = 0;
            if (ledc_channel_config(&c) != ESP_OK) {
                Logger::e("[sound] LEDC channel %u failed", i);
                return false;
            }
        }
        _queue = xQueueCreate(kQueueLen, sizeof(Cmd));
        if (!_queue) return false;
        if (xTaskCreate(_taskFn, "piezo", kStack, this, kPriority, &_task) != pdPASS) {
            vQueueDelete(_queue);
            _queue = nullptr;
            return false;
        }
        _ready = true;
        _self = this;
        esp_register_shutdown_handler(silence);
        Logger::i("[sound] piezo on GPIO%d/%d, volume %u", pinP, pinN, _volume);
        return true;
    }

    bool ready() const { return _ready; }

    // Hands a sound to the task (dropped if the queue is full).
    bool play(const ToneSequencer::Sound& s) {
        Cmd c;
        c.kind = CmdKind::Play;
        c.sound = s;
        return _post(c);
    }
    // Stops the running sound if it carries tag (0 = whatever plays).
    bool stop(uint8_t tag = 0) {
        Cmd c;
        c.kind = CmdKind::Stop;
        c.arg = tag;
        return _post(c);
    }
    bool setVolume(uint8_t volume) {
        Cmd c;
        c.kind = CmdKind::Volume;
        c.arg = volume > kVolumeMax ? kVolumeMax : volume;
        return _post(c);
    }
    // With or without the pitch correction kEq (Loudness.h); on by default.
    bool setEq(bool on) {
        Cmd c;
        c.kind = CmdKind::Eq;
        c.arg = on ? 1 : 0;
        return _post(c);
    }

    // Silent now, and the task writes nothing more: esp_restart() calls it.
    static void silence() {
        if (_self && _self->_task) vTaskSuspend(_self->_task);
        ledc_stop(kMode, kChanP, 0);
        ledc_stop(kMode, kChanN, 0);
    }

   private:
    static constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
    static constexpr ledc_timer_t kTimer = LEDC_TIMER_3;
    static constexpr ledc_channel_t kChanP = LEDC_CHANNEL_4;
    static constexpr ledc_channel_t kChanN = LEDC_CHANNEL_5;
    static constexpr uint8_t kQueueLen = 4;
    static constexpr uint32_t kStack = 3072;
    static constexpr UBaseType_t kPriority = 3;  // above loop(): steady timing
    static constexpr uint32_t kIdleWaitMs = 1000;

    enum class CmdKind : uint8_t { Play, Stop, Volume, Eq };
    struct Cmd {
        CmdKind kind;
        uint8_t arg;
        ToneSequencer::Sound sound;
    };

    static inline PiezoDriver* _self = nullptr;  // for silence()
    QueueHandle_t _queue = nullptr;
    TaskHandle_t _task = nullptr;
    bool _ready = false;
    uint8_t _volume = kVolumeDefault;
    bool _eq = true;
    // Task side.
    ToneSequencer _seq;
    uint16_t _hz = 0;
    uint16_t _w = 0;

    bool _post(const Cmd& c) {
        if (!_ready) return false;
        return xQueueSend(_queue, &c, 0) == pdTRUE;
    }

    static void _taskFn(void* arg) { ((PiezoDriver*)arg)->_run(); }

    void _run() {
        Cmd c;
        for (;;) {
            uint32_t now = millis();
            uint32_t wait = _seq.nextChangeMs(now);
            if (wait == 0) wait = kIdleWaitMs;
            if (xQueueReceive(_queue, &c, pdMS_TO_TICKS(wait) ? pdMS_TO_TICKS(wait) : 1) ==
                pdTRUE) {
                now = millis();
                switch (c.kind) {
                    case CmdKind::Play:
                        _seq.start(c.sound, now);
                        break;
                    case CmdKind::Stop:
                        if (c.arg == 0)
                            _seq.stop();
                        else
                            _seq.stop(c.arg);
                        break;
                    case CmdKind::Volume:
                        _volume = c.arg;
                        break;
                    case CmdKind::Eq:
                        _eq = c.arg != 0;
                        break;
                }
            }
            ToneSequencer::Output o = _seq.at(millis());
            _apply(o.hz, phaseTicks(o.hz, o.amp, _volume, _eq));
        }
    }

    void _apply(uint16_t hz, uint16_t w) {
        if (w == 0 || hz == 0) {
            if (_w == 0) return;
            _setDuty(0);
            _w = 0;
            return;
        }
        if (hz != _hz) {
            ledc_set_freq(kMode, kTimer, hz);
            _hz = hz;
        }
        if (w != _w) {
            _setDuty(w);
            _w = w;
        }
    }

    // P high from 0 for w ticks, N high from the middle for w ticks.
    void _setDuty(uint16_t w) {
        if (w > kPhaseMax) w = kPhaseMax;
        ledc_set_duty_with_hpoint(kMode, kChanP, w, 0);
        ledc_set_duty_with_hpoint(kMode, kChanN, w, kPhaseTicks / 2);
        ledc_update_duty(kMode, kChanP);
        ledc_update_duty(kMode, kChanN);
    }
};

}  // namespace sound
