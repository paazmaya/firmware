#define BRUCE_INPUT_EVENTS_HOST_TEST

#include "../../src/core/input_events.cpp"

#include <cassert>
#include <iostream>

static BruceInputTouchEvent touchEvent(
    BruceTouchPhase phase, uint16_t x, uint16_t y, uint32_t atMs, uint32_t generation
) {
    BruceInputTouchEvent event;
    event.phase = phase;
    event.x = x;
    event.y = y;
    event.atMs = atMs;
    event.generation = generation;
    return event;
}

static void testRetainedEvent() {
    BruceInputEventStore store;
    assert(store.publishAction(BruceInputAction::Select, 100, 3));
    assert(!store.consumeAction(BruceInputAction::Next, 200, 3));
    assert(store.consumeAction(BruceInputAction::Select, 200, 3));
    assert(!store.consumeAction(BruceInputAction::Select, 200, 3));
    assert(store.counters().consumed == 1);
}

static void testRetainedAnyWakeEvent() {
    BruceInputEventStore store;
    assert(store.publishAction(BruceInputAction::Any, 100, 3));
    assert(store.hasPending(150, 3));
    assert(store.consumeAction(BruceInputAction::Any, 150, 3));
    assert(!store.hasPending(150, 3));
}

static void testActionExpiryAndGeneration() {
    BruceInputEventStore store(100);
    assert(store.publishAction(BruceInputAction::Escape, 10, 1));
    assert(!store.consumeAction(BruceInputAction::Escape, 111, 1));
    assert(store.counters().expired == 1);

    assert(store.publishAction(BruceInputAction::Select, 200, 1));
    assert(!store.consumeAction(BruceInputAction::Select, 210, 2));
    assert(store.counters().expired == 2);
}

static void testNavigationCoalescing() {
    BruceInputEventStore store(250);
    assert(store.publishAction(BruceInputAction::Next, 10, 4));
    assert(store.publishAction(BruceInputAction::Next, 20, 4));
    assert(store.pendingCount() == 1);
    assert(store.counters().coalesced == 1);
    assert(store.publishAction(BruceInputAction::Next, 240, 4));
    assert(store.consumeAction(BruceInputAction::Next, 300, 4));
}

static void testTouchTransactionOrder() {
    BruceInputEventStore store;
    assert(store.publishTouch(touchEvent(BruceTouchPhase::Press, 10, 20, 100, 5)));
    assert(store.publishTouch(touchEvent(BruceTouchPhase::Move, 11, 21, 110, 5)));
    assert(store.publishTouch(touchEvent(BruceTouchPhase::Move, 12, 22, 120, 5)));
    assert(store.publishTouch(touchEvent(BruceTouchPhase::Release, 12, 22, 130, 5)));

    BruceInputTouchEvent received;
    assert(store.consumeTouch(received, 140, 5));
    assert(received.phase == BruceTouchPhase::Press);
    assert(received.x == 10 && received.y == 20);
    assert(store.consumeTouch(received, 140, 5));
    assert(received.phase == BruceTouchPhase::Move);
    assert(received.x == 12 && received.y == 22);
    assert(store.consumeTouch(received, 140, 5));
    assert(received.phase == BruceTouchPhase::Release);
    assert(store.counters().coalesced == 1);
}

static void testStaleTouchDoesNotLeak() {
    BruceInputEventStore store;
    assert(store.publishTouch(touchEvent(BruceTouchPhase::Press, 30, 40, 100, 7)));
    BruceInputTouchEvent received;
    assert(!store.consumeTouch(received, 110, 8));
    assert(store.counters().expired == 1);
}

static void testQueueOverflowIsVisible() {
    BruceInputEventStore store(1000);
    for (size_t i = 0; i < BruceInputEventStore::CAPACITY; i++) {
        assert(store.publishTouch(touchEvent(BruceTouchPhase::Press, i, i, i, 1)));
    }
    assert(!store.publishAction(BruceInputAction::Select, 20, 1));
    assert(store.counters().dropped == 1);
}

int main() {
    testRetainedEvent();
    testRetainedAnyWakeEvent();
    testActionExpiryAndGeneration();
    testNavigationCoalescing();
    testTouchTransactionOrder();
    testStaleTouchDoesNotLeak();
    testQueueOverflowIsVisible();
    std::cout << "input event tests passed\n";
    return 0;
}
