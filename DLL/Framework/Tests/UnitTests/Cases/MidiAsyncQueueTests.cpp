#include <gtest/gtest.h>

#include <vector>

#include "Mods/MidiAsyncQueue.hpp"

using MidiAsync::BoundedRingBuffer;
using MidiAsync::MidiOutCommand;
using MidiAsync::PortGenerationCoalescer;
using MidiAsync::RevertRetryQueue;
using MidiAsync::SeatFailureTracker;
using MidiAsync::ShortMidiMessage;

TEST(MidiAsyncQueue, EmptyFastPathAndBasicPushPop) {
	BoundedRingBuffer<ShortMidiMessage, 4> queue;
	EXPECT_TRUE(queue.EmptyFast());
	EXPECT_EQ(queue.Size(), 0u);

	ShortMidiMessage out{};
	EXPECT_FALSE(queue.TryPop(out));

	ShortMidiMessage first{ { 0xB0, 11, 64 }, 3, 0 };
	ShortMidiMessage second{ { 0xC0, 42, 0 }, 2, 1 };
	queue.PushDropOldest(first);
	queue.PushDropOldest(second);

	EXPECT_FALSE(queue.EmptyFast());
	EXPECT_EQ(queue.Size(), 2u);

	ASSERT_TRUE(queue.TryPop(out));
	EXPECT_EQ(out.data, first.data);
	EXPECT_EQ(out.length, 3u);
	EXPECT_EQ(out.seat, 0);

	ASSERT_TRUE(queue.TryPop(out));
	EXPECT_EQ(out.data, second.data);
	EXPECT_EQ(out.length, 2u);
	EXPECT_EQ(out.seat, 1);

	EXPECT_TRUE(queue.EmptyFast());
	EXPECT_FALSE(queue.TryPop(out));
}

TEST(MidiAsyncQueue, WraparoundAndDrainOrder) {
	BoundedRingBuffer<ShortMidiMessage, 4> queue;

	for (uint8_t i = 0; i < 3; ++i)
		queue.PushDropOldest(ShortMidiMessage{ { 0xB0, i, i }, 3, 0 });

	ShortMidiMessage popped{};
	ASSERT_TRUE(queue.TryPop(popped));
	EXPECT_EQ(popped.data[1], 0u);
	ASSERT_TRUE(queue.TryPop(popped));
	EXPECT_EQ(popped.data[1], 1u);

	// Push 3 more to wrap tail past the end of the underlying array.
	for (uint8_t i = 3; i < 6; ++i)
		queue.PushDropOldest(ShortMidiMessage{ { 0xB0, i, i }, 3, 0 });

	std::vector<uint8_t> drained;
	unsigned dropped = 99;
	const size_t count = queue.Drain([&](const ShortMidiMessage& msg) {
		drained.push_back(msg.data[1]);
	}, dropped);

	EXPECT_EQ(count, 4u);
	EXPECT_EQ(dropped, 0u);
	EXPECT_TRUE(queue.EmptyFast());
	EXPECT_EQ(drained, (std::vector<uint8_t>{ 2, 3, 4, 5 }));
}

TEST(MidiAsyncQueue, BoundedOverflowDropsOldest) {
	BoundedRingBuffer<ShortMidiMessage, 3> queue;

	for (uint8_t i = 1; i <= 5; ++i)
		queue.PushDropOldest(ShortMidiMessage{ { 0xC0, i, 0 }, 2, 0 });

	std::vector<uint8_t> drained;
	unsigned dropped = 0;
	const size_t count = queue.Drain([&](const ShortMidiMessage& msg) {
		drained.push_back(msg.data[1]);
	}, dropped);

	EXPECT_EQ(count, 3u);
	EXPECT_EQ(dropped, 2u);
	EXPECT_EQ(drained, (std::vector<uint8_t>{ 3, 4, 5 }));

	// Subsequent drain on empty queue reports zero drops and zero items.
	dropped = 99;
	EXPECT_EQ(queue.Drain([&](const ShortMidiMessage&) {}, dropped), 0u);
	EXPECT_EQ(dropped, 0u);
}

TEST(MidiAsyncQueue, ClearResetsBufferAndDrops) {
	BoundedRingBuffer<MidiOutCommand, 2> queue;

	MidiOutCommand cmd{};
	cmd.port = 1;
	cmd.SetDeviceName("Whammy DT");
	cmd.packet = 0x00002AC0u;

	queue.PushDropOldest(cmd);
	queue.PushDropOldest(cmd);
	queue.PushDropOldest(cmd);
	EXPECT_EQ(queue.Size(), 2u);

	queue.Clear();
	EXPECT_TRUE(queue.EmptyFast());
	EXPECT_EQ(queue.TakeDropped(), 0u);
	EXPECT_EQ(cmd.DeviceNameView(), "Whammy DT");
}

TEST(MidiAsyncQueue, PortGenerationCoalescer) {
	PortGenerationCoalescer coalescer;
	EXPECT_EQ(coalescer.Generation(), 0u);
	EXPECT_FALSE(coalescer.HasPendingUpdate(0));

	// Setting identical ports does not bump generation.
	EXPECT_FALSE(coalescer.SetDesiredPorts({ -1, -1 }));
	EXPECT_EQ(coalescer.Generation(), 0u);

	// Rapid updates coalesce into the latest snapshot with a higher generation.
	EXPECT_TRUE(coalescer.SetDesiredPorts({ 1, -1 }));
	EXPECT_TRUE(coalescer.SetDesiredPorts({ 1, 2 }));
	EXPECT_TRUE(coalescer.SetDesiredPorts({ 3, -1 }));
	EXPECT_EQ(coalescer.Generation(), 3u);
	EXPECT_TRUE(coalescer.HasPendingUpdate(0));

	const auto [ports, gen] = coalescer.Snapshot();
	EXPECT_EQ(ports, (std::array<int, 2>{ 3, -1 }));
	EXPECT_EQ(gen, 3u);
	EXPECT_FALSE(coalescer.HasPendingUpdate(gen));
}

TEST(MidiAsyncQueue, TryPushFailsClosedWhenFull) {
	BoundedRingBuffer<MidiOutCommand, 2> queue;

	MidiOutCommand first{};
	first.port = 0;
	first.packet = 0x000001C0u;

	MidiOutCommand second{};
	second.port = 0;
	second.packet = 0x000002C0u;

	MidiOutCommand overflow{};
	overflow.port = 0;
	overflow.packet = 0x000003C0u;

	EXPECT_TRUE(queue.TryPush(first));
	EXPECT_TRUE(queue.TryPush(second));
	EXPECT_FALSE(queue.TryPush(overflow));
	EXPECT_EQ(queue.Size(), 2u);
	EXPECT_EQ(queue.TakeDropped(), 0u);

	std::vector<uint32_t> drained;
	unsigned dropped = 99;
	const size_t count = queue.Drain([&](const MidiOutCommand& cmd) {
		drained.push_back(cmd.packet);
	}, dropped);

	EXPECT_EQ(count, 2u);
	EXPECT_EQ(dropped, 0u);
	EXPECT_EQ(drained, (std::vector<uint32_t>{ first.packet, second.packet }));
}

TEST(MidiAsyncQueue, DrainBeforeClosePreservesAllPendingCommands) {
	BoundedRingBuffer<MidiOutCommand, 4> queue;

	MidiOutCommand tune{};
	tune.port = 1;
	tune.packet = 0x00002AC0u;

	MidiOutCommand revert{};
	revert.port = 1;
	revert.packet = 0x00004EC0u;

	ASSERT_TRUE(queue.TryPush(tune));
	ASSERT_TRUE(queue.TryPush(revert));

	std::vector<uint32_t> events;
	unsigned dropped = 0;
	queue.Drain([&](const MidiOutCommand& cmd) {
		events.push_back(cmd.packet);
	}, dropped);
	events.push_back(0xFFFFFFFFu); // Close marker after drain.

	EXPECT_EQ(dropped, 0u);
	EXPECT_TRUE(queue.EmptyFast());
	EXPECT_EQ(events, (std::vector<uint32_t>{ tune.packet, revert.packet, 0xFFFFFFFFu }));
}

TEST(MidiAsyncQueue, MidiOutCommandSeatDefaultsAndPreservesSeat) {
	MidiOutCommand debugCmd{};
	EXPECT_EQ(debugCmd.seat, -1);

	BoundedRingBuffer<MidiOutCommand, 2> queue;
	MidiOutCommand p1{};
	p1.port = 0;
	p1.seat = 0;
	p1.attemptGeneration = 4;
	p1.packet = 0x000001C0u;

	MidiOutCommand p2{};
	p2.port = 1;
	p2.seat = 1;
	p2.attemptGeneration = 9;
	p2.packet = 0x000002C0u;

	ASSERT_TRUE(queue.TryPush(p1));
	ASSERT_TRUE(queue.TryPush(p2));

	MidiOutCommand out{};
	ASSERT_TRUE(queue.TryPop(out));
	EXPECT_EQ(out.seat, 0);
	EXPECT_EQ(out.attemptGeneration, 4u);
	ASSERT_TRUE(queue.TryPop(out));
	EXPECT_EQ(out.seat, 1);
	EXPECT_EQ(out.attemptGeneration, 9u);
}

TEST(MidiAsyncQueue, SeatFailureTrackerRecordsAndConsumesPerSeat) {
	SeatFailureTracker tracker;

	// Invalid seats are ignored safely.
	tracker.RecordFailure(-1, 1);
	tracker.RecordFailure(SeatFailureTracker::kMaxSeats, 1);
	tracker.RecordFailure(0, 0);
	EXPECT_FALSE(tracker.ConsumeFailure(-1, 1));
	EXPECT_FALSE(tracker.ConsumeFailure(SeatFailureTracker::kMaxSeats, 1));
	EXPECT_FALSE(tracker.ConsumeFailure(0, 1));
	EXPECT_FALSE(tracker.ConsumeFailure(1, 1));

	// Recording seat 0 does not affect seat 1, and consuming clears only that seat.
	tracker.RecordFailure(0, 2);
	EXPECT_FALSE(tracker.ConsumeFailure(1, 2));
	EXPECT_TRUE(tracker.ConsumeFailure(0, 2));
	EXPECT_FALSE(tracker.ConsumeFailure(0, 2));

	// Multiple seats can fail independently and Clear resets all of them.
	tracker.RecordFailure(0, 3);
	tracker.RecordFailure(1, 4);
	tracker.Clear();
	EXPECT_FALSE(tracker.ConsumeFailure(0, 3));
	EXPECT_FALSE(tracker.ConsumeFailure(1, 4));
}

TEST(MidiAsyncQueue, OldOutputFailureDoesNotInvalidateNewTune) {
	SeatFailureTracker tracker;
	tracker.RecordFailure(0, 7);
	EXPECT_FALSE(tracker.ConsumeFailure(0, 8));

	tracker.RecordFailure(0, 8);
	tracker.RecordFailure(0, 7);
	EXPECT_TRUE(tracker.ConsumeFailure(0, 8));
	EXPECT_FALSE(tracker.ConsumeFailure(0, 8));
}

TEST(MidiAsyncQueue, FailedRevertIsRetainedUntilRetryBeforeClose) {
	struct Player {
		bool tuned = true;
		int port = 1;
	};

	RevertRetryQueue<Player> reverts;
	Player oldPlayer;
	reverts.Add(std::move(oldPlayer));
	oldPlayer = Player{ false, 2 };
	EXPECT_FALSE(reverts.CanClose(true));

	int attempts = 0;
	reverts.RetryPending([&](Player& player) {
		++attempts;
		EXPECT_EQ(player.port, 1);
		if (attempts == 2)
			player.tuned = false;
	});
	EXPECT_FALSE(reverts.Empty());
	EXPECT_FALSE(reverts.CanClose(true));

	reverts.RetryPending([&](Player& player) {
		++attempts;
		player.tuned = false;
	});
	EXPECT_EQ(attempts, 2);
	EXPECT_TRUE(reverts.Empty());
	EXPECT_FALSE(reverts.CanClose(false));
	EXPECT_TRUE(reverts.CanClose(true));
}

TEST(MidiAsyncQueue, WorkerStartFlagRetriesAfterThreadConstructionError) {
	bool started = false;
	int launches = 0;
	const auto launch = [&] {
		++launches;
		if (launches == 1)
			throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
	};

	EXPECT_FALSE(MidiAsync::TryStartWorker(started, launch));
	EXPECT_FALSE(started);
	EXPECT_TRUE(MidiAsync::TryStartWorker(started, launch));
	EXPECT_TRUE(started);
	EXPECT_TRUE(MidiAsync::TryStartWorker(started, launch));
	EXPECT_EQ(launches, 2);
}
