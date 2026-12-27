#pragma once

#include "Framework/GameMemory.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

// A game address space for cases that run code against Framework::GameMemory. Only the bytes a case places can be
// read, so a read that touches anything else fails the way an unmapped page does in the game. A case can also
// change the memory partway through a read, the way the game thread frees or reuses an object while we walk it.
class FakeGameMemory final : public Framework::GameMemory {
public:
	using Address = Framework::GameAddress;

	void PutBytes(Address address, const void* data, size_t size) {
		const auto* source = static_cast<const unsigned char*>(data);
		for (size_t i = 0; i < size; ++i)
			bytes_[address + static_cast<Address>(i)] = source[i];
	}

	template <typename T>
	void Put(Address address, const T& value) {
		PutBytes(address, &value, sizeof(value));
	}

	// A game pointer is four bytes, whatever the host's pointer size.
	void PutPointer(Address address, Address target) {
		Put(address, target);
	}

	// Lays a string out as the game does: inside the string itself when it fits, otherwise at buffer.
	void PutString(Address address, const std::string& text, Address buffer) {
		constexpr size_t kInlineCapacity = 16;
		const bool isInline = text.size() < kInlineCapacity;
		const Address start = isInline ? address : buffer;
		const Address finish = start + static_cast<Address>(text.size());
		const Address storage = isInline ? address + 0x10 : finish + 1;

		Put(address, std::array<Address, 6>{ start, 0, 0, 0, finish, storage });
		PutBytes(start, text.c_str(), text.size() + 1);
	}

	// Lays out a Cheat Engine chain from base through offsets, one link every 0x1000 bytes from heap, and returns
	// the address the chain ends at.
	Address PutChain(Address base, const std::vector<unsigned int>& offsets, Address heap) {
		Address at = base;
		for (const unsigned int offset : offsets) {
			PutPointer(at, heap);
			at = heap + offset;
			heap += 0x1000;
		}

		return at;
	}

	void Erase(Address address, size_t size) {
		for (size_t i = 0; i < size; ++i)
			bytes_.erase(address + static_cast<Address>(i));
	}

	// Runs change once, right after the first read that covers address: that read still sees the old bytes,
	// every later one sees the change. Set it up after the layout is in place; the change usually captures the
	// fake by reference.
	void ChangeAfterReading(Address address, std::function<void()> change) {
		changes_.push_back({ address, std::move(change) });
	}

	bool ReadBytes(Address address, void* out, size_t size) const override {
		auto* target = static_cast<unsigned char*>(out);
		for (size_t i = 0; i < size; ++i) {
			const auto found = bytes_.find(address + static_cast<Address>(i));
			if (found == bytes_.end())
				return false;

			target[i] = found->second;
		}

		RunChangesCovering(address, size);
		return true;
	}

private:
	struct PendingChange {
		Address address = 0;
		std::function<void()> change;
	};

	void RunChangesCovering(Address address, size_t size) const {
		for (auto pending = changes_.begin(); pending != changes_.end(); ++pending) {
			const bool covered = pending->address >= address && pending->address - address < size;
			if (!covered)
				continue;

			// Taken out first, so a change can add another or read the fake without running itself again.
			const std::function<void()> change = std::move(pending->change);
			changes_.erase(pending);
			change();
			return;
		}
	}

	std::map<Address, unsigned char> bytes_;
	// Mutable because a read is what sets a change off, and ReadBytes is const like the game read it stands in for.
	mutable std::vector<PendingChange> changes_;
};
