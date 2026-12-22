#pragma once

#include <stddef.h>
#include <stdint.h>

inline constexpr uint32_t BRUCE_INPUT_TASK_INTERVAL_MS = 10;
inline constexpr uint32_t BRUCE_INPUT_FEEDBACK_YIELD_MS = 1;
inline constexpr uint32_t BRUCE_INPUT_POLL_INTERVAL_MS = 20;
inline constexpr uint32_t BRUCE_INPUT_REPEAT_INTERVAL_MS = 180;
inline constexpr uint32_t BRUCE_INPUT_HOLD_REPEAT_INTERVAL_MS = 200;
inline constexpr uint32_t BRUCE_INPUT_EVENT_VALIDITY_MS = 250;
inline constexpr uint32_t BRUCE_INPUT_EXPANDER_POLL_INTERVAL_MS = 250;
inline constexpr uint32_t BRUCE_INPUT_BOOT_DEBOUNCE_MS = 250;
inline constexpr uint32_t BRUCE_INPUT_I2C_TIMEOUT_MS = 20;
inline constexpr uint32_t BRUCE_INPUT_HAPTIC_PULSE_MS = 20;
inline constexpr uint32_t BRUCE_INPUT_SLOW_POLL_MS = 50;
inline constexpr uint32_t BRUCE_INPUT_RESET_SLOW_POLL_MS = 250;
inline constexpr uint32_t BRUCE_INPUT_RECOVERY_BACKOFF_MS = 1000;
inline constexpr uint32_t BRUCE_INPUT_WAKE_DELAY_MS = 20;

enum class BruceInputAction : uint8_t {
    None,
    Next,
    Prev,
    Up,
    Down,
    Select,
    Escape,
    NextPage,
    PrevPage,
    Any,
    Touch,
};

enum class BruceTouchPhase : uint8_t { Press, Move, Release };

struct BruceInputTouchEvent {
    BruceTouchPhase phase = BruceTouchPhase::Press;
    uint16_t x = 0;
    uint16_t y = 0;
    uint32_t sequence = 0;
    uint32_t atMs = 0;
    uint32_t generation = 0;
};

struct BruceInputCounters {
    uint32_t produced = 0;
    uint32_t consumed = 0;
    uint32_t expired = 0;
    uint32_t coalesced = 0;
    uint32_t dropped = 0;
};

class BruceInputEventStore {
public:
    static constexpr size_t CAPACITY = 32;
    static constexpr uint32_t DEFAULT_VALIDITY_MS = BRUCE_INPUT_EVENT_VALIDITY_MS;

    explicit BruceInputEventStore(uint32_t validityMs = DEFAULT_VALIDITY_MS)
        : validityMs_(validityMs) {}

    bool publishAction(BruceInputAction action, uint32_t atMs, uint32_t generation);
    bool publishTouch(const BruceInputTouchEvent &touch);
    bool consumeAction(BruceInputAction action, uint32_t nowMs, uint32_t generation, bool consume = true);
    bool consumeTouch(BruceInputTouchEvent &touch, uint32_t nowMs, uint32_t generation);
    bool peekAction(
        BruceInputAction action, uint32_t nowMs, uint32_t generation
    ) const;
    bool hasPending(uint32_t nowMs, uint32_t generation);
    void expire(uint32_t nowMs, uint32_t generation);
    void clear();
    const BruceInputCounters &counters() const { return counters_; }
    size_t pendingCount() const { return pendingCount_; }

private:
    struct Entry {
        bool active = false;
        BruceInputAction action = BruceInputAction::None;
        BruceInputTouchEvent touch;
        uint32_t atMs = 0;
        uint32_t generation = 0;
        uint32_t sequence = 0;
    };

    Entry *findFree();
    static bool isExpired(const Entry &entry, uint32_t nowMs, uint32_t currentGeneration, uint32_t validityMs);
    static bool isRepeatNavigation(BruceInputAction action);

    Entry entries_[CAPACITY];
    uint32_t validityMs_;
    uint32_t nextSequence_ = 1;
    size_t pendingCount_ = 0;
    BruceInputCounters counters_;
};

void inputPollBegin();
void inputPollEnd(uint32_t pollStartedMs);

bool inputConsumeAction(BruceInputAction action, bool consume = true);
bool inputConsumeTouch(BruceInputTouchEvent &touch);
bool inputAnyPending();
bool inputSerialPending();

void inputClearEvents();
uint32_t inputAdvanceUiGeneration();
uint32_t inputUiGeneration();
const BruceInputCounters &inputCounters();
uint32_t inputValidityMs();
size_t inputPendingCount();
uint32_t inputLastPollDurationMs();
uint32_t inputLastHeartbeatMs();
