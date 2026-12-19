#pragma once

#include "Framework/GameMemory.hpp"

#include <cstddef>
#include <map>
#include <vector>

// A game address space for cases that run code against Framework::GameMemory. Only the bytes a case places can be
// read, so a read that touches anything else fails the way an unmapped page does in the game.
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

	bool ReadBytes(Address address, void* out, size_t size) const override {
		auto* target = static_cast<unsigned char*>(out);
		for (size_t i = 0; i < size; ++i) {
			const auto found = bytes_.find(address + static_cast<Address>(i));
			if (found == bytes_.end())
				return false;

			target[i] = found->second;
		}

		return true;
	}

private:
	std::map<Address, unsigned char> bytes_;
};
