#include "input_events.h"

#ifndef BRUCE_INPUT_EVENTS_HOST_TEST
#include "globals.h"

#include "core/utils.h"

namespace {

BruceInputEventStore eventStore;
uint32_t currentUiGeneration = 0;
uint32_t lastHeartbeatMs = 0;
uint32_t lastPollDurationMs = 0;
bool wasTouched = false;
bool serialEventPending = false;
BruceInputTouchEvent lastTouch;
uint32_t lastRawActionAt[static_cast<uint8_t>(BruceInputAction::Any)] = {};

bool actionRaw(const BruceInputAction action) {
    switch (action) {
        case BruceInputAction::Next: return NextPress;
        case BruceInputAction::Prev: return PrevPress;
        case BruceInputAction::Up: return UpPress;
        case BruceInputAction::Down: return DownPress;
        case BruceInputAction::Select: return SelPress;
        case BruceInputAction::Escape: return EscPress;
        case BruceInputAction::NextPage: return NextPagePress;
        case BruceInputAction::PrevPage: return PrevPagePress;
        default: return false;
    }
}

void setActionRaw(const BruceInputAction action, bool pressed) {
    switch (action) {
        case BruceInputAction::Next: NextPress = pressed; break;
        case BruceInputAction::Prev: PrevPress = pressed; break;
        case BruceInputAction::Up: UpPress = pressed; break;
        case BruceInputAction::Down: DownPress = pressed; break;
        case BruceInputAction::Select: SelPress = pressed; break;
        case BruceInputAction::Escape: EscPress = pressed; break;
        case BruceInputAction::NextPage: NextPagePress = pressed; break;
        case BruceInputAction::PrevPage: PrevPagePress = pressed; break;
        default: break;
    }
}

void clearRawActions() {
    NextPress = false;
    PrevPress = false;
    UpPress = false;
    DownPress = false;
    SelPress = false;
    EscPress = false;
    NextPagePress = false;
    PrevPagePress = false;
    AnyKeyPress = false;
    SerialCmdPress = false;
    touchPoint.Clear();
}

void publishRawAction(const BruceInputAction action, bool raw, uint32_t nowMs) {
    if (!raw) {
        lastRawActionAt[static_cast<uint8_t>(action)] = 0;
        return;
    }

    const uint8_t index = static_cast<uint8_t>(action);
    uint32_t &lastAt = lastRawActionAt[index];
    const bool repeatNavigation =
        action == BruceInputAction::Next || action == BruceInputAction::Prev ||
        action == BruceInputAction::Up || action == BruceInputAction::Down;
    if (lastAt != 0 && (!repeatNavigation || nowMs - lastAt < BRUCE_INPUT_REPEAT_INTERVAL_MS)) return;
    if (eventStore.publishAction(action, nowMs, currentUiGeneration)) lastAt = nowMs;
}

void publishTouchPhase(BruceTouchPhase phase, const BruceInputTouchEvent &raw, uint32_t nowMs) {
    BruceInputTouchEvent event = raw;
    event.phase = phase;
    event.atMs = nowMs;
    eventStore.publishTouch(event);
}

} // namespace
#endif

bool BruceInputEventStore::publishAction(
    BruceInputAction action, uint32_t at, uint32_t generation
) {
    for (Entry &entry : entries_) {
        if (!entry.active || entry.action != action || entry.generation != generation) continue;
        if (isRepeatNavigation(action)) {
            entry.atMs = at;
            entry.sequence = nextSequence_++;
            counters_.coalesced++;
            return true;
        }
    }

    Entry *entry = findFree();
    if (!entry) {
        counters_.dropped++;
        return false;
    }
    entry->active = true;
    entry->action = action;
    entry->atMs = at;
    entry->generation = generation;
    entry->sequence = nextSequence_++;
    pendingCount_++;
    counters_.produced++;
    return true;
}

bool BruceInputEventStore::publishTouch(const BruceInputTouchEvent &touch) {
    if (touch.phase == BruceTouchPhase::Move) {
        Entry *latestMove = nullptr;
        for (Entry &entry : entries_) {
            if (entry.active && entry.action == BruceInputAction::Touch &&
                entry.touch.phase == BruceTouchPhase::Move && entry.generation == touch.generation) {
                if (!latestMove || entry.sequence > latestMove->sequence) latestMove = &entry;
            }
        }
        if (latestMove) {
            latestMove->touch = touch;
            latestMove->atMs = touch.atMs;
            latestMove->sequence = nextSequence_++;
            counters_.coalesced++;
            return true;
        }
    }

    Entry *entry = findFree();
    if (!entry) {
        counters_.dropped++;
        return false;
    }
    entry->active = true;
    entry->action = BruceInputAction::Touch;
    entry->touch = touch;
    entry->atMs = touch.atMs;
    entry->generation = touch.generation;
    entry->sequence = nextSequence_++;
    pendingCount_++;
    counters_.produced++;
    return true;
}

bool BruceInputEventStore::consumeAction(
    BruceInputAction action, uint32_t nowMs, uint32_t generation, bool consume
) {
    expire(nowMs, generation);
    Entry *oldest = nullptr;
    for (Entry &entry : entries_) {
        if (!entry.active || entry.action != action || entry.generation != generation) continue;
        if (!oldest || entry.sequence < oldest->sequence) oldest = &entry;
    }
    if (!oldest) return false;
    if (consume) {
        oldest->active = false;
        pendingCount_--;
        counters_.consumed++;
    }
    return true;
}

bool BruceInputEventStore::consumeTouch(
    BruceInputTouchEvent &touch, uint32_t nowMs, uint32_t generation
) {
    expire(nowMs, generation);
    Entry *oldest = nullptr;
    for (Entry &entry : entries_) {
        if (!entry.active || entry.action != BruceInputAction::Touch ||
            entry.generation != generation)
            continue;
        if (!oldest || entry.sequence < oldest->sequence) oldest = &entry;
    }
    if (!oldest) return false;
    touch = oldest->touch;
    oldest->active = false;
    pendingCount_--;
    counters_.consumed++;
    return true;
}

bool BruceInputEventStore::peekAction(
    BruceInputAction action, uint32_t nowMs, uint32_t generation
) const {
    for (const Entry &entry : entries_) {
        if (entry.active && entry.action == action && entry.generation == generation &&
            !isExpired(entry, nowMs, generation, validityMs_))
            return true;
    }
    return false;
}

bool BruceInputEventStore::hasPending(uint32_t nowMs, uint32_t generation) {
    expire(nowMs, generation);
    for (const Entry &entry : entries_) {
        if (entry.active && entry.generation == generation) return true;
    }
    return false;
}

void BruceInputEventStore::expire(uint32_t nowMs, uint32_t currentGeneration) {
    for (Entry &entry : entries_) {
        if (!entry.active) continue;
        if (!isExpired(entry, nowMs, currentGeneration, validityMs_)) continue;
        entry.active = false;
        pendingCount_--;
        counters_.expired++;
    }
}

void BruceInputEventStore::clear() {
    for (Entry &entry : entries_) entry.active = false;
    pendingCount_ = 0;
}

BruceInputEventStore::Entry *BruceInputEventStore::findFree() {
    for (Entry &entry : entries_) {
        if (!entry.active) return &entry;
    }
    return nullptr;
}

bool BruceInputEventStore::isExpired(
    const Entry &entry, uint32_t nowMs, uint32_t currentGeneration, uint32_t validityMs
) {
    return entry.generation != currentGeneration || static_cast<uint32_t>(nowMs - entry.atMs) > validityMs;
}

bool BruceInputEventStore::isRepeatNavigation(BruceInputAction action) {
    return action == BruceInputAction::Next || action == BruceInputAction::Prev ||
           action == BruceInputAction::Up || action == BruceInputAction::Down ||
           action == BruceInputAction::NextPage || action == BruceInputAction::PrevPage;
}

#ifndef BRUCE_INPUT_EVENTS_HOST_TEST
void inputPollBegin() {
    inputLock();
    const uint32_t nowMs = millis();
    if (AnyKeyPress && !eventStore.hasPending(nowMs, currentUiGeneration))
        eventStore.publishAction(BruceInputAction::Any, nowMs, currentUiGeneration);
    if (SerialCmdPress) {
        serialEventPending = true;
        for (uint8_t raw = static_cast<uint8_t>(BruceInputAction::Next);
             raw <= static_cast<uint8_t>(BruceInputAction::PrevPage); raw++) {
            const BruceInputAction action = static_cast<BruceInputAction>(raw);
            if (actionRaw(action)) eventStore.publishAction(action, nowMs, currentUiGeneration);
        }
    }
    clearRawActions();
    inputUnlock();
}

void inputPollEnd(uint32_t pollStartedMs) {
    const uint32_t startedMs = millis();
    const bool touched = touchPoint.pressed;
    if (touched) {
        lastTouch.x = touchPoint.x;
        lastTouch.y = touchPoint.y;
    }

    inputLock();
    eventStore.expire(startedMs, currentUiGeneration);
    if (touched && !wasTouched) {
        lastTouch.generation = currentUiGeneration;
        publishTouchPhase(BruceTouchPhase::Press, lastTouch, startedMs);
    }
    else if (touched) publishTouchPhase(BruceTouchPhase::Move, lastTouch, startedMs);
    else if (wasTouched) {
        publishTouchPhase(BruceTouchPhase::Release, lastTouch, startedMs);
#if defined(HAS_TOUCH)
        if (lastTouch.generation == currentUiGeneration)
            touchHeatMap(BruceTouchPoint{true, lastTouch.x, lastTouch.y});
#endif
    }

    for (uint8_t raw = static_cast<uint8_t>(BruceInputAction::Next);
         raw <= static_cast<uint8_t>(BruceInputAction::PrevPage); raw++) {
        const BruceInputAction action = static_cast<BruceInputAction>(raw);
        publishRawAction(action, actionRaw(action), startedMs);
    }

    for (uint8_t raw = static_cast<uint8_t>(BruceInputAction::Next);
         raw <= static_cast<uint8_t>(BruceInputAction::PrevPage); raw++) {
        const BruceInputAction action = static_cast<BruceInputAction>(raw);
        setActionRaw(action, actionRaw(action) || eventStore.peekAction(action, startedMs, currentUiGeneration));
    }
    AnyKeyPress = AnyKeyPress || eventStore.hasPending(startedMs, currentUiGeneration);
    wasTouched = touched;
    lastHeartbeatMs = startedMs;
    lastPollDurationMs = millis() - pollStartedMs;
    inputUnlock();
}

bool inputConsumeAction(BruceInputAction action, bool consume) {
    if (action == BruceInputAction::None) return false;
    inputLock();
    const bool pending = eventStore.consumeAction(action, millis(), currentUiGeneration, consume);
    if (pending && consume) {
        setActionRaw(action, false);
        serialEventPending = false;
        AnyKeyPress = eventStore.hasPending(millis(), currentUiGeneration);
    }
    inputUnlock();
    return pending;
}

bool inputConsumeTouch(BruceInputTouchEvent &touch) {
    inputLock();
    const bool pending = eventStore.consumeTouch(touch, millis(), currentUiGeneration);
    if (!eventStore.hasPending(millis(), currentUiGeneration)) AnyKeyPress = false;
    inputUnlock();
    return pending;
}

bool inputAnyPending() {
    inputLock();
    const bool pending =
        AnyKeyPress || eventStore.hasPending(millis(), currentUiGeneration);
    inputUnlock();
    return pending;
}

bool inputSerialPending() {
    inputLock();
    if (!eventStore.hasPending(millis(), currentUiGeneration)) serialEventPending = false;
    const bool pending = serialEventPending;
    inputUnlock();
    return pending;
}

void inputClearEvents() {
    inputLock();
    eventStore.clear();
    clearRawActions();
    wasTouched = false;
    serialEventPending = false;
    inputUnlock();
}

uint32_t inputAdvanceUiGeneration() {
    inputLock();
    currentUiGeneration++;
    eventStore.expire(millis(), currentUiGeneration);
    inputUnlock();
    return currentUiGeneration;
}

uint32_t inputUiGeneration() {
    inputLock();
    const uint32_t generation = currentUiGeneration;
    inputUnlock();
    return generation;
}
const BruceInputCounters &inputCounters() { return eventStore.counters(); }
uint32_t inputValidityMs() { return BruceInputEventStore::DEFAULT_VALIDITY_MS; }
size_t inputPendingCount() {
    inputLock();
    const size_t pending = eventStore.pendingCount();
    inputUnlock();
    return pending;
}
uint32_t inputLastPollDurationMs() { return lastPollDurationMs; }
uint32_t inputLastHeartbeatMs() { return lastHeartbeatMs; }
#endif
