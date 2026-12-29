#include "../stdafx.h"
#include "Midi.hpp"
#include "MidiAsyncQueue.hpp"
#include "MidiRouting.hpp"
#include "RiffRepeater.hpp"
#include "../SongTuning.hpp"
#include "../SongSession.hpp"

#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_map>

namespace Setting = Settings::Setting;

namespace {
	// Split a string on a delimiter, keeping the trailing piece even if the user forgot a trailing comma.
	std::vector<std::string> SplitString(std::string str, const std::string& delim) {
		std::vector<std::string> parts;
		size_t position = 0;
		while ((position = str.find(delim)) != std::string::npos) {
			parts.push_back(str.substr(0, position));
			str.erase(0, position + delim.length());
		}
		parts.push_back(str);
		return parts;
	}
}

// Midi codes should follow this guide: http://fmslogo.sourceforge.net/manual/midi-table.html
namespace Midi {
	namespace Digitech {
		namespace WhammyDT {
			inline std::map<char, char> activeBypassMap = {

				// Whammy
				{AsMidiByte(0), AsMidiByte(21)}, // +2 OCT
				{AsMidiByte(1), AsMidiByte(22)}, // +1 OCT
				{AsMidiByte(2), AsMidiByte(23)}, // +5th
				{AsMidiByte(3), AsMidiByte(24)}, // +4th
				{AsMidiByte(4), AsMidiByte(25)}, // -2nd
				{AsMidiByte(5), AsMidiByte(26)}, // -4th
				{AsMidiByte(6), AsMidiByte(27)}, // -5th
				{AsMidiByte(7), AsMidiByte(28)}, // -1 OCT
				{AsMidiByte(8), AsMidiByte(29)}, // -2 OCT
				{AsMidiByte(9), AsMidiByte(30)}, // Dive Bomb

				// Detune
				{AsMidiByte(10), AsMidiByte(31)}, // Deep
				{AsMidiByte(11), AsMidiByte(32)}, // Shallow

				// Harmony (Up Pos || Down Pos)
				{AsMidiByte(12), AsMidiByte(33)}, // +2nd || +3rd
				{AsMidiByte(13), AsMidiByte(34)}, // +b 3rd || +3rd
				{AsMidiByte(14), AsMidiByte(35)}, // +3rd || +4th
				{AsMidiByte(15), AsMidiByte(36)}, // +4th || +5th
				{AsMidiByte(16), AsMidiByte(37)}, // +5th || +6th
				{AsMidiByte(17), AsMidiByte(38)}, // +5th || +7th
				{AsMidiByte(18), AsMidiByte(39)}, // -4th || -3rd
				{AsMidiByte(19), AsMidiByte(40)}, // -5th || -4th
				{AsMidiByte(20), AsMidiByte(41)}, // -1 OCT || +1 OCT

				// Drop Tune Effect
				{AsMidiByte(42), AsMidiByte(60)}, // +1
				{AsMidiByte(43), AsMidiByte(61)}, // +2
				{AsMidiByte(44), AsMidiByte(62)}, // +3
				{AsMidiByte(45), AsMidiByte(63)}, // +4
				{AsMidiByte(46), AsMidiByte(64)}, // +5
				{AsMidiByte(47), AsMidiByte(65)}, // +6
				{AsMidiByte(48), AsMidiByte(66)}, // +7
				{AsMidiByte(49), AsMidiByte(67)}, // +OCT
				{AsMidiByte(50), AsMidiByte(68)}, // +OCT + Dry

				{AsMidiByte(51), AsMidiByte(69)}, // -OCT + Dry || Nice :eyes:
				{AsMidiByte(52), AsMidiByte(70)}, // -OCT
				{AsMidiByte(53), AsMidiByte(71)}, // -7
				{AsMidiByte(54), AsMidiByte(72)}, // -6
				{AsMidiByte(55), AsMidiByte(73)}, // -5
				{AsMidiByte(56), AsMidiByte(74)}, // -4
				{AsMidiByte(57), AsMidiByte(75)}, // -3
				{AsMidiByte(58), AsMidiByte(76)}, // -2
				{AsMidiByte(59), AsMidiByte(77)}, // -1

				{AsMidiByte(78), AsMidiByte(78)} // NULL (Use for E Standard / other tunings that can't be used on the pedal)
			};

			inline std::vector<float> semiTones = {
				24.0f, 12.0f, 7.0f, 5.0f, 2.0f, -5.0f, -7.0f, -12.0f, -24.0f, -36.0f,
			};

			void AutoTuning(Player& player, int highestTuning, float TrueTuning_Hertz);
			void AutoTrueTuningPastLimits(Player& player, int relativeTuning, float TrueTuning_Hertz);
			void AutoTrueTuning(Player& player, int TrueTuning_Hertz);
		}


		namespace BassWhammy {
			inline std::map<char, char> activeBypassMap = {
				// Classic Mode

				// Whammy
				{AsMidiByte(1), AsMidiByte(22)}, // +2 OCT
				{AsMidiByte(2), AsMidiByte(23)}, // +1 OCT
				{AsMidiByte(3), AsMidiByte(24)}, // +5th
				{AsMidiByte(4), AsMidiByte(25)}, // +4th
				{AsMidiByte(5), AsMidiByte(26)}, // +2nd
				{AsMidiByte(6), AsMidiByte(27)}, // -2nd
				{AsMidiByte(7), AsMidiByte(28)}, // -4th
				{AsMidiByte(8), AsMidiByte(29)}, // -5th
				{AsMidiByte(9), AsMidiByte(30)}, // -1 OCT
				{AsMidiByte(10), AsMidiByte(31)}, // Dive Bomb

				// Detune
				{AsMidiByte(11), AsMidiByte(32)}, // Deep
				{AsMidiByte(12), AsMidiByte(33)}, // Shallow

				// Harmony (Up Pos || Down Pos)
				{AsMidiByte(13), AsMidiByte(34)}, // -4th || +3rd
				{AsMidiByte(14), AsMidiByte(35)}, // -4th || +5th
				{AsMidiByte(15), AsMidiByte(36)}, // -5th || +5th
				{AsMidiByte(16), AsMidiByte(37)}, // +5th || +6th
				{AsMidiByte(17), AsMidiByte(38)}, // +5th || +OCT
				{AsMidiByte(18), AsMidiByte(39)}, // -OCT || -4th
				{AsMidiByte(19), AsMidiByte(40)}, // -OCT || +OCT
				{AsMidiByte(20), AsMidiByte(41)}, // +OCT || +10th
				{AsMidiByte(21), AsMidiByte(42)}, // +1 OCT || +2 OCT

				// Chords Mode

				// Whammy
				{AsMidiByte(43), AsMidiByte(64)}, // +2 OCT
				{AsMidiByte(44), AsMidiByte(65)}, // +1 OCT
				{AsMidiByte(45), AsMidiByte(66)}, // +5th
				{AsMidiByte(46), AsMidiByte(67)}, // +4th
				{AsMidiByte(47), AsMidiByte(68)}, // +2nd
				{AsMidiByte(48), AsMidiByte(69)}, // -2nd
				{AsMidiByte(49), AsMidiByte(70)}, // -4th
				{AsMidiByte(50), AsMidiByte(71)}, // -5th
				{AsMidiByte(51), AsMidiByte(72)}, // -1 OCT
				{AsMidiByte(52), AsMidiByte(73)}, // Dive Bomb

				// Detune
				{AsMidiByte(53), AsMidiByte(74)}, // Deep
				{AsMidiByte(54), AsMidiByte(75)}, // Shallow

				// Harmony (Up Pos || Down Pos)
				{AsMidiByte(55), AsMidiByte(76)}, // -4th || +3rd
				{AsMidiByte(56), AsMidiByte(77)}, // -4th || +5th
				{AsMidiByte(57), AsMidiByte(78)}, // -5th || +5th
				{AsMidiByte(58), AsMidiByte(79)}, // +5th || +6th
				{AsMidiByte(59), AsMidiByte(80)}, // +5th || +OCT
				{AsMidiByte(60), AsMidiByte(81)}, // -OCT || -4th
				{AsMidiByte(61), AsMidiByte(82)}, // -OCT || +OCT
				{AsMidiByte(62), AsMidiByte(83)}, // +OCT || +10th
				{AsMidiByte(63), AsMidiByte(84)}, // +1 OCT || +2 OCT
			};

			inline std::vector<float> semiTones = {
				24.0f, 12.0f, 7.0f, 5.0f, 2.0f, -2.0f, -5.0f, -7.0f, -12.0f, -36.0f
			};

			// Bass Whammy
			void AutoTuningAndTrueTuning(Player& player, int highestTuning, float TrueTuning_Hertz);
		}

		// Documentation for this is hard to find because not many places call it the "Whammy 4" / "Whammy V4" etc.
		// Here is a link to a Whammy 4 manual that I was able to find for future reference.
		// https://www.manualslib.com/manual/380879/Digitech-Whammy.html
		namespace WhammyFour {
			inline std::map<char, char> activeBypassMap = {
				// Classic Mode

				// Detune
				{AsMidiByte(1), AsMidiByte(18)}, // Shallow
				{AsMidiByte(2), AsMidiByte(19)}, // Deep

				{AsMidiByte(3), AsMidiByte(20)}, // +2 OCT
				{AsMidiByte(4), AsMidiByte(21)}, // +1 OCT
				{AsMidiByte(5), AsMidiByte(22)}, // -1 OCT
				{AsMidiByte(6), AsMidiByte(23)}, // -2 OCT
				{AsMidiByte(7), AsMidiByte(24)}, // Dive Bomb  (-3 OCT)
				{AsMidiByte(8), AsMidiByte(25)}, // Drop Tune (- 2 semitones || OPPOSITE)

				// Harmony (Up Pos || Down Pos)
				{AsMidiByte(9), AsMidiByte(26)}, // -OCT || +OCT
				{AsMidiByte(10), AsMidiByte(27)}, // -5th || -4th
				{AsMidiByte(11), AsMidiByte(28)}, // -4th || -3rd
				{AsMidiByte(12), AsMidiByte(29)}, // +5th || +7th
				{AsMidiByte(13), AsMidiByte(30)}, // +5th || +6th
				{AsMidiByte(14), AsMidiByte(31)}, // +4th || +5th
				{AsMidiByte(15), AsMidiByte(32)}, // +3rd || +4th
				{AsMidiByte(16), AsMidiByte(33)}, // +b3rd || +3rd
				{AsMidiByte(17), AsMidiByte(34)}, // +2nd || +3rd
			};
			inline std::vector<float> semiTones = {
				24.0f, 12.0f, -12.0f, -24.0f, -36.0f
			};

			void AutoTuningAndTrueTuning(Player& player, int highestTuning, float TrueTuning_Hertz);
		}

		namespace WhammyFive {
			inline std::map<char, char> activeBypassMap = {
				// Classic Mode

				// Whammy
				{AsMidiByte(1), AsMidiByte(22)}, // +2 OCT
				{AsMidiByte(2), AsMidiByte(23)}, // +1 OCT
				{AsMidiByte(3), AsMidiByte(24)}, // +5th
				{AsMidiByte(4), AsMidiByte(25)}, // +4th
				{AsMidiByte(5), AsMidiByte(26)}, // -2nd
				{AsMidiByte(6), AsMidiByte(27)}, // -4th
				{AsMidiByte(7), AsMidiByte(28)}, // -5th
				{AsMidiByte(8), AsMidiByte(29)}, // -1 OCT
				{AsMidiByte(9), AsMidiByte(30)}, // -2 OCT
				{AsMidiByte(10), AsMidiByte(31)}, // Dive Bomb

				// Detune
				{AsMidiByte(11), AsMidiByte(32)}, // Deep
				{AsMidiByte(12), AsMidiByte(33)}, // Shallow

				// Harmony (Up Pos || Down Pos)
				{AsMidiByte(13), AsMidiByte(34)}, // -4th || +3rd
				{AsMidiByte(14), AsMidiByte(35)}, // -4th || +5th
				{AsMidiByte(15), AsMidiByte(36)}, // -5th || +5th
				{AsMidiByte(16), AsMidiByte(37)}, // +5th || +6th
				{AsMidiByte(17), AsMidiByte(38)}, // +5th || +OCT
				{AsMidiByte(18), AsMidiByte(39)}, // -OCT || -4th
				{AsMidiByte(19), AsMidiByte(40)}, // -OCT || +OCT
				{AsMidiByte(20), AsMidiByte(41)}, // +OCT || +10th
				{AsMidiByte(21), AsMidiByte(42)}, // +1 OCT || +2 OCT

				// Chords Mode

				// Whammy
				{AsMidiByte(43), AsMidiByte(64)}, // +2 OCT
				{AsMidiByte(44), AsMidiByte(65)}, // +1 OCT
				{AsMidiByte(45), AsMidiByte(66)}, // +5th
				{AsMidiByte(46), AsMidiByte(67)}, // +4th
				{AsMidiByte(47), AsMidiByte(68)}, // +2nd
				{AsMidiByte(48), AsMidiByte(69)}, // -2nd
				{AsMidiByte(49), AsMidiByte(70)}, // -4th
				{AsMidiByte(50), AsMidiByte(71)}, // -5th
				{AsMidiByte(51), AsMidiByte(72)}, // -1 OCT
				{AsMidiByte(52), AsMidiByte(73)}, // Dive Bomb

				// Detune
				{AsMidiByte(53), AsMidiByte(74)}, // Deep
				{AsMidiByte(54), AsMidiByte(75)}, // Shallow

				// Harmony (Up Pos || Down Pos)
				{AsMidiByte(55), AsMidiByte(76)}, // -4th || +3rd
				{AsMidiByte(56), AsMidiByte(77)}, // -4th || +5th
				{AsMidiByte(57), AsMidiByte(78)}, // -5th || +5th
				{AsMidiByte(58), AsMidiByte(79)}, // +5th || +6th
				{AsMidiByte(59), AsMidiByte(80)}, // +5th || +OCT
				{AsMidiByte(60), AsMidiByte(81)}, // -OCT || -4th
				{AsMidiByte(61), AsMidiByte(82)}, // -OCT || +OCT
				{AsMidiByte(62), AsMidiByte(83)}, // +OCT || +10th
				{AsMidiByte(63), AsMidiByte(84)}, // +1 OCT || +2 OCT
			};
			inline std::vector<float> semiTones = {
				24.0f, 12.0f, 7.0f, 5.0f, -2.0f, -5.0f, -7.0f, -12.0f, -24.0f, -36.0f
			};

			void AutoTuningAndTrueTuning(Player& player, int highestTuning, float TrueTuning_Hertz);
		}
	}

	namespace Software {
		void AutoTuning(Player& player, int highestTuning, float reference);
		void ReloadSettings(Player& player, const Setup& setup);
	}

	// Always add to the end of this list, even if it makes sense logically to put it in the middle.
	// The order of this list is driven by setting data, so if you put something in the middle it ruins everyone's settings using a lower option.
	static const std::vector<MidiPedal> supportedPedals = {
		MidiPedal("DIGITECH Whammy DT", 11, 0, 0, true, true, Digitech::WhammyDT::semiTones, Digitech::WhammyDT::activeBypassMap, Digitech::WhammyDT::AutoTuning),
		MidiPedal("DIGITECH Bass Whammy", 11, 0, 0, true, true, Digitech::BassWhammy::semiTones, Digitech::BassWhammy::activeBypassMap, Digitech::BassWhammy::AutoTuningAndTrueTuning),
		MidiPedal("DIGITECH Whammy 5", 11, 0, 0, true, true, Digitech::WhammyFive::semiTones, Digitech::WhammyFive::activeBypassMap, Digitech::WhammyFive::AutoTuningAndTrueTuning),
		MidiPedal("Software Pedal", 0, 0, 0, true, true, std::vector<float>{}, {}, Software::AutoTuning, true),
		MidiPedal("DIGITECH Whammy 4", 11, 0, 0, true, true, Digitech::WhammyFour::semiTones, Digitech::WhammyFour::activeBypassMap, Digitech::WhammyFour::AutoTuningAndTrueTuning),
	};

	namespace {
		struct DeviceSnapshot {
			std::shared_ptr<const std::vector<MIDIOUTCAPSA>> outputs;
			std::vector<MIDIINCAPSA> inputs;
			uint64_t generation = 0;
		};

		struct CachedMidiOut {
			HMIDIOUT handle = nullptr;
			std::string deviceName;
		};

		constexpr size_t kMaxPendingMidiInputEvents = 256;
		constexpr size_t kMaxPendingMidiOutCommands = 128;

		std::atomic<std::shared_ptr<const DeviceSnapshot>> deviceSnapshot;
		MidiAsync::BoundedRingBuffer<MidiAsync::ShortMidiMessage, kMaxPendingMidiInputEvents> midiInputEvents;
		MidiAsync::BoundedRingBuffer<MidiAsync::MidiOutCommand, kMaxPendingMidiOutCommands> midiOutQueue;
		MidiAsync::SeatFailureTracker seatOutputFailures;
		std::array<uint64_t, 2> nextAttemptGenerations{};
		std::atomic<MMRESULT> lastOutputError{ MMSYSERR_NOERROR };

		std::mutex workerMutex;
		std::condition_variable_any workerWake;
		MidiAsync::PortGenerationCoalescer desiredInputPorts;
		uint64_t desiredScanGen = 0;
		uint64_t desiredCloseOutputsGen = 0;
		std::stop_source workerStop;
		std::thread workerThread;
		bool workerStarted = false;
		bool workerShuttingDown = false;
		std::vector<Player> retiredPlayers;
		std::array<std::atomic<unsigned>, 2> pendingRevertCounts{};

		void CloseCachedOutputs(std::unordered_map<int, CachedMidiOut>& openOutputs) {
			for (auto& [port, cached] : openOutputs) {
				if (cached.handle)
					midiOutClose(cached.handle);
			}
			openOutputs.clear();
		}

		bool OpenCachedOutput(int port, std::string_view expectedName, std::unordered_map<int, CachedMidiOut>& openOutputs, HMIDIOUT& outHandle) {
			if (port < 0 || static_cast<unsigned>(port) >= midiOutGetNumDevs()) {
				lastOutputError.store(MMSYSERR_BADDEVICEID, std::memory_order_relaxed);
				LOG_ERROR("(MIDI) MIDI OUT port " << port << " is out of range" << std::endl);
				return false;
			}

			const auto it = openOutputs.find(port);
			if (it != openOutputs.end()) {
				if (expectedName.empty() || it->second.deviceName == expectedName) {
					outHandle = it->second.handle;
					return true;
				}
				midiOutClose(it->second.handle);
				openOutputs.erase(it);
			}

			const UINT winPort = static_cast<UINT>(port);
			MIDIOUTCAPSA caps{};
			const MMRESULT capsResult = midiOutGetDevCapsA(winPort, &caps, sizeof(caps));
			if (capsResult != MMSYSERR_NOERROR) {
				lastOutputError.store(capsResult, std::memory_order_relaxed);
				LOG_ERROR("(MIDI) Failed to query MIDI OUT port " << port << " (MMRESULT=" << capsResult << ")" << std::endl);
				return false;
			}

			if (!expectedName.empty() && expectedName != caps.szPname) {
				lastOutputError.store(MMSYSERR_BADDEVICEID, std::memory_order_relaxed);
				LOG_ERROR("(MIDI) MIDI OUT port " << port << " device mismatch: expected '" << expectedName << "', found '" << caps.szPname << "'" << std::endl);
				return false;
			}

			HMIDIOUT handle = nullptr;
			const MMRESULT openResult = midiOutOpen(&handle, winPort, 0, 0, CALLBACK_NULL);
			if (openResult != MMSYSERR_NOERROR) {
				lastOutputError.store(openResult, std::memory_order_relaxed);
				LOG_ERROR("(MIDI) Failed to open MIDI OUT port " << port << " (MMRESULT=" << openResult << ")" << std::endl);
				return false;
			}

			openOutputs[port] = CachedMidiOut{ handle, caps.szPname };
			outHandle = handle;
			return true;
		}

		void SendCommandOnWorker(const MidiAsync::MidiOutCommand& cmd, std::unordered_map<int, CachedMidiOut>& openOutputs) {
			const std::string_view expectedName = cmd.DeviceNameView();
			HMIDIOUT handle = nullptr;
			if (!OpenCachedOutput(cmd.port, expectedName, openOutputs, handle)) {
				seatOutputFailures.RecordFailure(cmd.seat, cmd.attemptGeneration);
				return;
			}

			MMRESULT sendResult = midiOutShortMsg(handle, cmd.packet);
			if (sendResult == MMSYSERR_NOERROR) {
				lastOutputError.store(MMSYSERR_NOERROR, std::memory_order_relaxed);
				return;
			}

			// Reopen once on send failure in case the driver reset the handle.
			const auto it = openOutputs.find(cmd.port);
			if (it != openOutputs.end()) {
				midiOutClose(it->second.handle);
				openOutputs.erase(it);
			}

			if (!OpenCachedOutput(cmd.port, expectedName, openOutputs, handle)) {
				seatOutputFailures.RecordFailure(cmd.seat, cmd.attemptGeneration);
				LOG_ERROR("(MIDI) Failed to reopen MIDI OUT port " << cmd.port << std::endl);
				return;
			}

			sendResult = midiOutShortMsg(handle, cmd.packet);
			lastOutputError.store(sendResult, std::memory_order_relaxed);
			if (sendResult != MMSYSERR_NOERROR) {
				seatOutputFailures.RecordFailure(cmd.seat, cmd.attemptGeneration);
				LOG_ERROR("(MIDI) Failed to send MIDI OUT message on port " << cmd.port << " (MMRESULT=" << sendResult << ")" << std::endl);
				const auto retryIt = openOutputs.find(cmd.port);
				if (retryIt != openOutputs.end()) {
					midiOutClose(retryIt->second.handle);
					openOutputs.erase(retryIt);
				}
			}
		}

		void ScanDevicesOnWorker(uint64_t generation) {
			auto outputs = std::make_shared<std::vector<MIDIOUTCAPSA>>(midiOutGetNumDevs());
			for (unsigned port = 0; port < outputs->size(); ++port)
				midiOutGetDevCapsA(port, &(*outputs)[port], sizeof(MIDIOUTCAPSA));

			auto snapshot = std::make_shared<DeviceSnapshot>();
			snapshot->outputs = std::move(outputs);
			snapshot->inputs.assign(midiInGetNumDevs(), {});
			for (unsigned port = 0; port < snapshot->inputs.size(); ++port)
				midiInGetDevCapsA(port, &snapshot->inputs[port], sizeof(MIDIINCAPSA));

			snapshot->generation = generation;
			deviceSnapshot.store(std::move(snapshot), std::memory_order_release);
		}
	}

	void RespondToMidiIn(double, std::vector<unsigned char>* message, void* userData);

	namespace {
		void ApplyInputPortsOnWorker(const std::array<int, 2>& targetPorts,
			std::array<std::unique_ptr<RtMidiIn>, 2>& openInputs,
			std::array<int, 2>& openPorts) {
			for (size_t i = 0; i < openInputs.size(); ++i) {
				if (openPorts[i] != targetPorts[i]) {
					openInputs[i].reset();
					openPorts[i] = -1;
				}
			}

			const unsigned numInputs = midiInGetNumDevs();
			for (size_t i = 0; i < openInputs.size(); ++i) {
				const int port = targetPorts[i];
				if (port < 0 || openPorts[i] == port)
					continue;

				if (static_cast<unsigned>(port) >= numInputs) {
					LOG_ERROR("No MIDI IN ports available!" << std::endl);
					continue;
				}

				// An unplugged or busy device must not throw out of this thread (that ends the game).
				try {
					auto midiin = std::make_unique<RtMidiIn>();
					midiin->openPort(static_cast<unsigned int>(port));
					midiin->setCallback(&RespondToMidiIn, reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
					midiin->ignoreTypes(false, false, true);
					openInputs[i] = std::move(midiin);
					openPorts[i] = port;
				}
				catch (RtMidiError& error) {
					LOG_ERROR("(MIDI) Couldn't listen to MIDI IN device " << port << ": " << error.getMessage() << std::endl);
				}
			}
		}

		void MidiWorkerLoop(std::stop_token stop) {
			uint64_t appliedScanGen = 0;
			uint64_t appliedInputGen = 0;
			uint64_t appliedCloseOutputsGen = 0;
			std::array<std::unique_ptr<RtMidiIn>, 2> openInputs;
			std::array<int, 2> openInputPorts{ -1, -1 };
			std::unordered_map<int, CachedMidiOut> openOutputs;
			MidiAsync::RevertRetryQueue<Player> pendingReverts;

			auto drainOutputs = [&]() {
				unsigned dropped = 0;
				midiOutQueue.Drain([&](const MidiAsync::MidiOutCommand& cmd) {
					SendCommandOnWorker(cmd, openOutputs);
				}, dropped);
				if (dropped)
					LOG_WARNING("(MIDI OUT) Dropped " << dropped << " queued messages" << std::endl);
			};

			while (true) {
				uint64_t targetScanGen = appliedScanGen;
				uint64_t targetCloseOutputsGen = appliedCloseOutputsGen;
				std::array<int, 2> targetInputPorts = openInputPorts;
				uint64_t targetInputGen = appliedInputGen;
				bool hasOutputWork = false;

				{
					std::unique_lock lock(workerMutex);
					workerWake.wait(lock, stop, [&] {
						return desiredScanGen != appliedScanGen
							|| desiredInputPorts.HasPendingUpdate(appliedInputGen)
							|| desiredCloseOutputsGen != appliedCloseOutputsGen
							|| !retiredPlayers.empty()
							|| !midiOutQueue.EmptyFast();
					});

					const bool outputDone = midiOutQueue.EmptyFast() && retiredPlayers.empty()
						&& pendingReverts.Empty();
					if (stop.stop_requested() && outputDone)
						break;

					targetScanGen = desiredScanGen;
					targetCloseOutputsGen = desiredCloseOutputsGen;
					if (desiredInputPorts.HasPendingUpdate(appliedInputGen)) {
						const auto [ports, gen] = desiredInputPorts.Snapshot();
						targetInputPorts = ports;
						targetInputGen = gen;
					}
					hasOutputWork = !midiOutQueue.EmptyFast();
					for (auto& player : retiredPlayers)
						pendingReverts.Add(std::move(player));
					retiredPlayers.clear();
				}

				// Always drain queued output commands first so tuning/revert messages are not delayed by device scans or input opens.
				if (hasOutputWork || targetCloseOutputsGen != appliedCloseOutputsGen)
					drainOutputs();

				pendingReverts.RetryPending([&](Player& player) {
					RevertAutomatedTuning(player);
					if (!player.tuned)
						pendingRevertCounts[static_cast<size_t>(player.seat)].fetch_sub(1,
							std::memory_order_release);
				});

				const bool revertsQueued = pendingReverts.CanClose(midiOutQueue.EmptyFast());
				if (targetCloseOutputsGen != appliedCloseOutputsGen && revertsQueued) {
					CloseCachedOutputs(openOutputs);
					appliedCloseOutputsGen = targetCloseOutputsGen;
				}

				if (targetScanGen != appliedScanGen) {
					ScanDevicesOnWorker(targetScanGen);
					appliedScanGen = targetScanGen;
				}

				if (targetInputGen != appliedInputGen) {
					ApplyInputPortsOnWorker(targetInputPorts, openInputs, openInputPorts);
					appliedInputGen = targetInputGen;
				}
			}

			drainOutputs();

			for (auto& input : openInputs)
				input.reset();

			CloseCachedOutputs(openOutputs);
		}

		bool EnsureWorkerStartedLocked() {
			if (workerStarted || workerShuttingDown)
				return workerStarted;

			return MidiAsync::TryStartWorker(workerStarted, [] {
				workerThread = std::thread(MidiWorkerLoop, workerStop.get_token());
			});
		}
	}

	void RequestDeviceScan() {
		bool started = false;
		{
			std::scoped_lock lock(workerMutex);
			if (workerShuttingDown)
				return;
			++desiredScanGen;
			started = EnsureWorkerStartedLocked();
		}
		if (started)
			workerWake.notify_one();
		else
			LOG_ERROR("(MIDI) Could not start MIDI worker for device scan" << std::endl);
	}

	uint64_t GetDeviceSnapshotGeneration() {
		const auto snapshot = deviceSnapshot.load(std::memory_order_acquire);
		return snapshot ? snapshot->generation : 0;
	}

	std::shared_ptr<const std::vector<MIDIOUTCAPSA>> GetOutputDevices() {
		const auto snapshot = deviceSnapshot.load(std::memory_order_acquire);
		return snapshot ? snapshot->outputs : nullptr;
	}

	template<class Device>
	static int FindPort(const std::vector<Device>& devices, std::string_view name, bool legacy) {
		for (size_t port = 0; port < devices.size(); ++port) {
			if (devices[port].szPname == name)
				return static_cast<int>(port);
		}
		for (size_t port = 0; port < devices.size(); ++port) {
			if (!name.empty() && std::string_view(devices[port].szPname).find(name) != std::string_view::npos)
				return static_cast<int>(port);
		}
		return legacy && name.empty() && !devices.empty() ? 0 : -1;
	}

	int FindInput(std::string_view name, bool legacy) {
		if (name.empty())
			return -1;

		const auto snapshot = deviceSnapshot.load(std::memory_order_acquire);
		return snapshot ? FindPort(snapshot->inputs, name, legacy) : -1;
	}

	void Configure(Player& player, const Setup& setup, bool legacy) {
		player = Player{};
		if (setup.pedal < 1 || static_cast<size_t>(setup.pedal) > supportedPedals.size())
			return;

		player.pedal = supportedPedals[setup.pedal - 1];
		const auto outputs = GetOutputDevices();
		if (outputs) {
			player.output = FindPort(*outputs, setup.output, legacy);
			if (player.output >= 0)
				player.outputName = (*outputs)[player.output].szPname;
		}
		player.chordsMode = setup.chords;
		player.pedal.PC_Channel = AsMidiByte(setup.channel);
		player.pedal.CC_Channel = AsMidiByte(setup.channel);
		if (player.pedal.softwarePedal)
			Software::ReloadSettings(player, setup);
	}

	bool CanSendShift(const Player& player, int shift) {
		if (shift < -12 || shift > 12)
			return false;
		if (shift == 0 || !player.pedal.softwarePedal)
			return true;
		if (player.sendSemitoneCommand != programChangeStatus && player.sendSemitoneCommand != controlChangeStatus)
			return false;
		return player.semiToneMap.contains(AsMidiByte(shift));
	}

	static unsigned OutputChannels(const Player& player) {
		if (!player.pedal.softwarePedal)
			return MidiRouting::ChannelBit(player.pedal.PC_Channel) | MidiRouting::ChannelBit(player.pedal.CC_Channel);

		unsigned channels = 0;
		if (player.sendSemitoneCommand == programChangeStatus)
			channels |= MidiRouting::ChannelBit(player.pedal.PC_Channel);
		if (player.sendSemitoneCommand == controlChangeStatus)
			channels |= MidiRouting::ChannelBit(player.pedal.CC_Channel);
		if (player.sendTrueTuningCommand)
			channels |= MidiRouting::ChannelBit(player.sendTrueTuningChannel);
		return channels;
	}

	bool OutputsOverlap(const Player& first, const Player& second) {
		return MidiRouting::OutputsOverlap(first.output, OutputChannels(first), second.output, OutputChannels(second));
	}

	// A controller sends 0 to 127. Doubling it puts 100% at 50 and leaves room to go faster.
	void SetSpeedFromController(unsigned char value) {
		RiffRepeater::SetSpeed(value * 2.f, true);
		RiffRepeater::SyncTimeStretch();
		RiffRepeater::saveNewRRSpeedToFile = true;
	}

	bool IsValidMidiMessage(const MidiAsync::ShortMidiMessage& message, bool controlSpeed) {
		const size_t messageSize = message.length;

		if (messageSize < 1) // Empty Message
			return false;

		switch (message.data[0]) {
			case MidiCommands::NoteOff:
				if (messageSize != 3) {
					LOG_ERROR("(MIDI IN) Invalid NoteOff" << std::endl);
					return false;
				}
				LOG_INFO("(MIDI IN) NoteOff. Key = " << static_cast<int>(message.data[1]) << ". Velocity = " << static_cast<int>(message.data[2]) << std::endl);
				break;
			case MidiCommands::NoteOn:
				if (messageSize != 3) {
					LOG_ERROR("(MIDI IN) Invalid NoteOn" << std::endl);
					return false;
				}
				LOG_INFO("(MIDI IN) NoteOn. Key = " << static_cast<int>(message.data[1]) << ". Velocity = " << static_cast<int>(message.data[2]) << std::endl);
				break;
			case MidiCommands::AfterTouch:
				if (messageSize != 3) {
					LOG_ERROR("(MIDI IN) Invalid AfterTouch" << std::endl);
					return false;
				}
				LOG_INFO("(MIDI IN) AfterTouch. Key = " << static_cast<int>(message.data[1]) << ". Touch = " << static_cast<int>(message.data[2]) << std::endl);
				break;
			case MidiCommands::CC:
				if (messageSize != 3) {
					LOG_ERROR("(MIDI IN) Invalid CC" << std::endl);
					return false;
				}

				LOG_INFO("(MIDI IN) CC. Controller# = " << static_cast<int>(message.data[1]) << ". Value = " << std::dec << static_cast<int>(message.data[2]) << std::endl);

				if (controlSpeed)
					SetSpeedFromController(message.data[2]);
				break;
			case MidiCommands::PC:
				if (messageSize != 2) {
					LOG_ERROR("(MIDI IN) Invalid PC" << std::endl);
					return false;
				}
				LOG_INFO("(MIDI IN) PC. Instrument# = " << static_cast<int>(message.data[1]) << std::endl);
				break;
			case MidiCommands::Pressure:
				if (messageSize != 2) {
					LOG_ERROR("(MIDI IN) Invalid Pressure" << std::endl);
					return false;
				}
				break;
			case MidiCommands::PitchBend: // Pitch Bend
				if (messageSize != 3) {
					LOG_ERROR("(MIDI IN) Invalid PitchBend" << std::endl);
					return false;
				}
				LOG_INFO("(MIDI IN) PitchBend. LSB = " << static_cast<int>(message.data[1]) << ". MSB = " << static_cast<int>(message.data[2]) << std::endl);
				break;
			default:
				if (message.data[0] >= 0xF0) { // System Command
					LOG_INFO("(MIDI IN) System: ");
					for (size_t i = 0; i < messageSize; i++) {
						LOG_NOHEAD(static_cast<int>(message.data[i]) << " ");
					}
					LOG_NOHEAD("" << std::endl);
				}
				else { // Unknown Midi Command
					LOG_WARNING("(MIDI IN) Unknown: ");
					for (size_t i = 0; i < messageSize; i++) {
						LOG_NOHEAD(static_cast<int>(message.data[i]) << " ");
					}
					LOG_NOHEAD("" << std::endl);
					return false;
				}
				break;
		}
		return true;
	}

	void RespondToMidiIn(double, std::vector<unsigned char>* message, void* userData) {
		if (!message || message->empty())
			return;

		MidiAsync::ShortMidiMessage packed;
		const size_t copyLen = std::min<size_t>(message->size(), packed.data.size());
		for (size_t i = 0; i < copyLen; ++i)
			packed.data[i] = (*message)[i];
		packed.length = static_cast<uint8_t>(copyLen);
		packed.seat = static_cast<int>(reinterpret_cast<uintptr_t>(userData));

		midiInputEvents.PushDropOldest(packed);
	}

	void ProcessMidiInputEvents(bool controlSpeed) {
		unsigned dropped = 0;
		midiInputEvents.Drain([controlSpeed](const MidiAsync::ShortMidiMessage& message) {
			IsValidMidiMessage(message, controlSpeed);
		}, dropped);

		if (dropped)
			LOG_WARNING("(MIDI IN) Dropped " << dropped << " queued messages" << std::endl);
	}

	void ClearMidiInputEvents() {
		midiInputEvents.Clear();
		seatOutputFailures.Clear();
	}

	void SetDesiredInputPorts(std::array<int, 2> ports) {
		bool changed = false;
		bool started = false;
		{
			std::scoped_lock lock(workerMutex);
			if (workerShuttingDown)
				return;
			changed = desiredInputPorts.SetDesiredPorts(ports);
			if (changed || !workerStarted)
				started = EnsureWorkerStartedLocked();
		}
		if (started)
			workerWake.notify_one();
		else if (changed)
			LOG_ERROR("(MIDI) Could not start MIDI worker for input ports" << std::endl);
	}

	bool ConsumeOutputFailure(int seat, uint64_t attemptGeneration) {
		return seatOutputFailures.ConsumeFailure(seat, attemptGeneration);
	}

	void RetireFailedRevert(Player& player) {
		if (!player.tuned)
			return;

		{
			std::scoped_lock lock(workerMutex);
			retiredPlayers.push_back(std::move(player));
			pendingRevertCounts[static_cast<size_t>(retiredPlayers.back().seat)].fetch_add(1,
				std::memory_order_release);
		}

		workerWake.notify_one();
	}

	bool HasPendingRevert(int seat) {
		if (seat < 0 || static_cast<size_t>(seat) >= pendingRevertCounts.size())
			return false;

		return pendingRevertCounts[static_cast<size_t>(seat)].load(std::memory_order_acquire) != 0;
	}

	void CloseOutputs() {
		bool notify = false;
		{
			std::scoped_lock lock(workerMutex);
			if (workerStarted && !workerShuttingDown) {
				++desiredCloseOutputsGen;
				notify = true;
			}
		}
		if (notify)
			workerWake.notify_one();
	}

	void Shutdown() {
		std::thread threadToJoin;
		{
			std::scoped_lock lock(workerMutex);
			workerStop.request_stop();
			if (workerThread.joinable())
				threadToJoin = std::move(workerThread);
		}

		workerWake.notify_all();
		if (threadToJoin.joinable())
			threadToJoin.join();

		{
			std::scoped_lock lock(workerMutex);
			workerShuttingDown = true;
		}
		midiInputEvents.Clear();
		seatOutputFailures.Clear();
	}

	template<size_t Size>
	static bool SendMessage(const Player& player, const std::array<unsigned char, Size>& message) {
		if (player.output < 0)
			return false;

		DWORD packet = 0;
		for (size_t i = 0; i < Size; ++i)
			packet |= static_cast<DWORD>(message[i]) << (i * 8);

		MidiAsync::MidiOutCommand cmd;
		cmd.port = player.output;
		cmd.seat = player.seat;
		cmd.attemptGeneration = player.attemptGeneration;
		cmd.SetDeviceName(player.outputName);
		cmd.packet = static_cast<uint32_t>(packet);

		{
			std::scoped_lock lock(workerMutex);
			if (workerShuttingDown)
				return false;
			if (!EnsureWorkerStartedLocked())
				return false;
			if (!midiOutQueue.TryPush(cmd)) {
				LOG_ERROR("(MIDI OUT) Output queue full; refusing message for port " << player.output << std::endl);
				return false;
			}
		}

		workerWake.notify_one();
		return true;
	}

	bool SendProgramChange(Player& player, char program, char alternativeChannel) {
		const char channel = alternativeChannel == kUnusedMidiSelector ? player.pedal.PC_Channel : alternativeChannel;
		const auto message = MidiRouting::ProgramChange(channel, program);
		if (!SendMessage(player, message)) {
			player.sendFailed = true;
			return false;
		}

		player.lastPC = message[1];
		LOG_INFO("(MIDI) Port " << player.output << " PC " << int(channel) << ": " << int(message[1]) << std::endl);
		return true;
	}

	bool SendControlChange(Player& player, char value, char alternativeBank, char alternativeChannel) {
		const char controller = alternativeBank == kUnusedMidiSelector ? player.pedal.CC_Bank : alternativeBank;
		const char channel = alternativeChannel == kUnusedMidiSelector ? player.pedal.CC_Channel : alternativeChannel;
		const auto message = MidiRouting::ControlChange(channel, controller, value);
		if (!SendMessage(player, message)) {
			player.sendFailed = true;
			return false;
		}

		player.lastCC = message[2];
		LOG_INFO("(MIDI) Port " << player.output << " CC " << int(channel) << ": " << int(message[1]) << " " << int(message[2]) << std::endl);
		return true;
	}

	/// <summary>
	/// Formats a tuning, true tuning, and instrument for the log, ex: "Tuning = { -2, 0, 0, 0, 0, 0 } . True Tuning = A440 . IsBass = false"
	/// </summary>
	static std::string DescribeTuning(const std::array<byte, 6>& tuning, int trueTuning_Hertz, bool bass) {
		std::ostringstream description;
		description << "Tuning = { ";
		for (size_t i = 0; i < tuning.size(); i++)
			description << (i ? ", " : "") << static_cast<int>(static_cast<signed char>(tuning[i])); // The game stores -5 as 251.
		description << " } . True Tuning = A" << trueTuning_Hertz << " . IsBass = " << std::boolalpha << bass;
		return description.str();
	}

	static bool ApplySongTuning(Player& player, const std::array<byte, 6>& tuning, int reference,
		bool bass, const char* source) {
		if (player.output < 0 || !player.pedal.autoTuneFunction)
			return false;

		const bool fixBass = Settings::IsOn(Setting::ExtendedRangeFixBassTuning);
		const auto highest = MidiRouting::HighestString(tuning, bass, fixBass, reference);
		if (!highest)
			return false;

		player.sendFailed = false;
		player.revertFailedLogged = false;
		if (player.seat >= 0 && static_cast<size_t>(player.seat) < nextAttemptGenerations.size())
			player.attemptGeneration = ++nextAttemptGenerations[static_cast<size_t>(player.seat)];
		player.pedal.autoTuneFunction(player, *highest + player.tuningOffset, static_cast<float>(reference));
		player.tuned = true;
		if (player.sendFailed) {
			RevertAutomatedTuning(player);
			return false;
		}
		LOG_INFO("(MIDI) Port " << player.output << " auto-tuned (" << source << ") "
			<< DescribeTuning(tuning, reference, bass) << std::endl);
		return true;
	}

	bool AutomateTuning(Player& player, unsigned seat, bool multiplayer) {
		const auto songPlayer = SongSession::GetCurrentPlayerPointer(seat);
		const auto chart = SongSession::GetChart(seat);
		if (!songPlayer || !chart)
			return false;

		bool pathResolved = false;
		const auto path = SongTuning::GetPath(&pathResolved, seat);
		if (!pathResolved && multiplayer)
			return false;

		const auto strings = SongTuning::GetCurrentTuning(false, seat);
		const auto reference = SongTuning::GetArrangementReference(seat, multiplayer);
		const bool sameSong = songPlayer == SongSession::GetCurrentPlayerPointer(seat) && chart == SongSession::GetChart(seat);
		if (!strings || !reference || !sameSong)
			return false;

		const bool bass = pathResolved ? path == SongTuning::Path::Bass : SongTuning::IsPlayerOnBass();
		return ApplySongTuning(player, *strings, *reference, bass, "Song");
	}

	bool TryTuningInTuner(Player& player, unsigned seat, bool multiplayer) {
		if (multiplayer) {
			bool pathResolved = false;
			const auto path = SongTuning::GetPath(&pathResolved, seat);
			const auto selected = SongTuning::GetSelectedTuning(seat);
			return pathResolved && selected && ApplySongTuning(player, selected->strings, selected->reference,
				path == SongTuning::Path::Bass, "Multiplayer tuner");
		}

		const Tuning tuner = SongTuning::GetTuningAtTuner(false);
		const auto reference = SongTuning::GetArrangementReference(seat, false);
		const std::array<byte, 6> strings{ tuner.lowE, tuner.strA, tuner.strD, tuner.strG, tuner.strB, tuner.highE };
		return tuner.lowE != Tuning().lowE && reference &&
			ApplySongTuning(player, strings, *reference, SongTuning::IsOnBassPath(), "Tuner");
	}

	void RevertAutomatedTuning(Player& player) {
		if (!player.tuned)
			return;

		if (player.output < 0) {
			player.revertFailedLogged = false;
			player.tuned = false;
			player.sentSemitoneInThisSong = false;
			player.sentTrueTuningInThisSong = false;
			player.lastPC = 666;
			player.lastCC = 0;
			player.lastDropPC = 0;
			return;
		}

		bool allSent = true;

		if (player.pedal.softwarePedal) {
			if (player.sentSemitoneInThisSong) {
				bool sent = true;
				if (player.sendSemitoneCommand == programChangeStatus)
					sent = SendProgramChange(player, AsMidiByte(player.semiToneShutoffTrigger));
				else if (player.sendSemitoneCommand == controlChangeStatus)
					sent = SendControlChange(player, AsMidiByte(player.semiToneShutoffTrigger));

				if (sent)
					player.sentSemitoneInThisSong = false;
				else
					allSent = false;
			}
			if (player.sentTrueTuningInThisSong) {
				const auto trigger = AsMidiByte(player.trueTuningShutoffTrigger);
				const auto channel = AsMidiByte(player.sendTrueTuningChannel);
				bool sent = true;
				if (player.sendTrueTuningCommand == programChangeStatus)
					sent = SendProgramChange(player, trigger, channel);
				else if (player.sendTrueTuningCommand == controlChangeStatus)
					sent = SendControlChange(player, trigger, AsMidiByte(player.trueTuningBank), channel);

				if (sent)
					player.sentTrueTuningInThisSong = false;
				else
					allSent = false;
			}
		}
		else if (player.lastPC != 666) {
			const auto& bypass = player.pedal.activeBypassMap;
			const int lastPC = player.lastPC;
			if (player.lastDropPC && player.lastDropPC != lastPC) {
				if (const auto it = bypass.find(AsMidiByte(player.lastDropPC)); it != bypass.end()) {
					if (SendProgramChange(player, it->second))
						player.lastDropPC = 0;
					else
						allSent = false;
				}
			}
			if (const auto it = bypass.find(AsMidiByte(lastPC)); it != bypass.end()) {
				if (SendProgramChange(player, it->second))
					player.lastPC = 666;
				else
					allSent = false;
			}
			else {
				player.lastPC = 666;
			}
			if (player.lastCC) {
				if (SendControlChange(player, 0))
					player.lastCC = 0;
				else
					allSent = false;
			}
		}

		if (!allSent) {
			if (!player.revertFailedLogged) {
				player.revertFailedLogged = true;
				LOG_WARNING("(MIDI) Port " << player.output << " failed to enqueue revert messages; will retry" << std::endl);
			}
			return;
		}

		player.revertFailedLogged = false;
		player.tuned = false;
		player.sentSemitoneInThisSong = false;
		player.sentTrueTuningInThisSong = false;
		player.lastPC = 666;
		player.lastCC = 0;
		player.lastDropPC = 0;
	}

	std::string GetTuningOffsetName(int offset) {
		switch (offset) {
			case -3: 
				return "G Standard / Drop F (Up)";
				break;
			case -2:
				return "F# Standard / Drop E (Up)";
				break;
			case -1:
				return "F Standard / Drop Eb (Up)";
				break;
			case 0:
				return "E Standard / Drop D";
				break;
			case 1:
				return "Eb Standard / Drop C#";
				break;
			case 2:
				return "D Standard / Drop C";
				break;
			case 3:
				return "C# Standard / Drop B";
				break;
			case 4:
				return "C Standard / Drop A#";
				break;
			case 5:
				return "B Standard / Drop A";
				break;
			case 6:
				return "A# Standard / Drop G#";
				break;
			case 7:
				return "A Standard / Drop G";
				break;
			case 8:
				return "G# Standard / Drop F#";
				break;
			case 9:
				return "G Standard / Drop F (Down)";
				break;
			case 10:
				return "F# Standard / Drop E (Down)";
				break;
			case 11:
				return "F Standard / Drop Eb (Down)";
				break;
			case 12:
				return "E Standard / Drop D (Down)";
				break;
			default:
				return "UNKNOWN TUNING";
				break;
		}
	}

	// Pedal Specific Functions

	// Digitech
	namespace Digitech {
		namespace WhammyDT {
			/// <summary>
			/// Auto Tune with the pedal "Digitech Whammy DT". Tuning names (in comments) are based off a guitar in E Standard.
			/// </summary>
			/// <param name="highestTuning"> - Highest tuned string in the current song's tuning</param>
			void AutoTuning(Player& player, int highestTuning, float TrueTuning_Hertz) {
				bool alreadyAttemptedTrueTune = false;

				switch (highestTuning) {

					// Above E Standard
				case 12:
					if (SendProgramChange(player, 49)) // E Standard +OCT
						player.lastDropPC = 49;
					break;
				case 11:
					[[fallthrough]];
				case 10:
					[[fallthrough]];
				case 9:
					[[fallthrough]];
				case 8:
					[[fallthrough]];
				case 7:

					if (SendProgramChange(player, 48)) // B Standard
						player.lastDropPC = 48;

					if (highestTuning > 7) { // If the pedal doesn't have a dedicated setting, let's force it to work ;) | Needs to be below SendPC or it will not turn off the Whammy side
						AutoTrueTuningPastLimits(player, highestTuning - 7, TrueTuning_Hertz);
						alreadyAttemptedTrueTune = true;
					}
					break;
				case 6:
					if (SendProgramChange(player, 47)) // Bb Standard
						player.lastDropPC = 47;
					break;
				case 5:
					if (SendProgramChange(player, 46)) // A Standard
						player.lastDropPC = 46;
					break;
				case 4:
					if (SendProgramChange(player, 45)) // Ab Standard
						player.lastDropPC = 45;
					break;
				case 3:
					if (SendProgramChange(player, 44)) // G Standard
						player.lastDropPC = 44;
					break;
				case 2:
					if (SendProgramChange(player, 43)) // F# Standard
						player.lastDropPC = 43;
					break;
				case 1:
					if (SendProgramChange(player, 42)) // F Standard
						player.lastDropPC = 42;
					break;

					// E Standard
				case 0:
					player.lastPC = 666; // E Standard. Doesn't do anything, just sets the proper player.lastPC.
					player.lastDropPC = 0;
					break;

					// Below E Standard
				case -1:
					if (SendProgramChange(player, 59)) // Eb Standard
						player.lastDropPC = 59;
					break;
				case -2:
					if (SendProgramChange(player, 58)) // D Standard
						player.lastDropPC = 58;
					break;
				case -3:
					if (SendProgramChange(player, 57)) // C# Standard
						player.lastDropPC = 57;
					break;
				case -4:
					if (SendProgramChange(player, 56)) // C Standard
						player.lastDropPC = 56;
					break;
				case -5:
					if (SendProgramChange(player, 55)) // B Standard
						player.lastDropPC = 55;
					break;
				case -6:
					if (SendProgramChange(player, 54)) // Bb Standard
						player.lastDropPC = 54;
					break;
				case -7:
					[[fallthrough]];
				case -8:
					[[fallthrough]];
				case -9:
					[[fallthrough]];
				case -10:
					[[fallthrough]];
				case -11:
					if (SendProgramChange(player, 53)) // A Standard
						player.lastDropPC = 53;

					if (highestTuning < -7) { // If the pedal doesn't have a dedicated setting, let's force it to work ;) | Needs to be below SendPC or it will not turn off the Whammy side
						AutoTrueTuningPastLimits(player, highestTuning + 7, TrueTuning_Hertz);
						alreadyAttemptedTrueTune = true;
					}
					break;
				case -12:
					if (SendProgramChange(player, 52)) // E Standard -OCT
						player.lastDropPC = 52;
					break;

				default:

					if (highestTuning <= 24.0f || highestTuning >= -36.0f) { // Attempt to fake it, and maybe we'll make it.
						AutoTrueTuningPastLimits(player, highestTuning, TrueTuning_Hertz);
						alreadyAttemptedTrueTune = true;
					}
					else
						player.lastPC = 666; // Doesn't do anything, just sets the proper player.lastPC.
					break;
				}

				if (!alreadyAttemptedTrueTune && TrueTuning_Hertz != 440.f && TrueTuning_Hertz != 220.f)
					AutoTrueTuning(player, static_cast<int>(TrueTuning_Hertz));
			}

			/// <summary>
			/// Auto Tuning (past limits of pedal) and True-Tune with the pedal "Digitech Whammy DT". Based on the work done by PoizenJam.
			/// </summary>
			/// <param name="relativeTuning"> - Tuning from song minus what has already been tuned</param>
			/// <param name="TrueTuning_Hertz"> - True tuning (non-concert pitch)</param>
			void AutoTrueTuningPastLimits(Player& player, int relativeTuning, float TrueTuning_Hertz) {
				int temp_PC, temp_CC;
				float Target_Hertz, Target_Semitones;

				// Find Target Hertz of combined True Tuning and Drop Tuning. If A < 260, double it before calculation.
				if (TrueTuning_Hertz < 260.0f)
					Target_Hertz = (float)(TrueTuning_Hertz * 2.0f * powf(2.0f, (relativeTuning / 12.0f)));
				else
					Target_Hertz = (float)(TrueTuning_Hertz * powf(2.0f, (relativeTuning / 12.0f)));

				// Convert Target_Hertz to Semitones(relative to A440)
				Target_Semitones = (float)(12.0f * log2(Target_Hertz / 440.0f));

				// Calculate PC needed to achieve target Semitones. If-Else block :(
				if ((roundf(Target_Semitones * 100) / 100) < -24.00f)
					temp_PC = 9;
				else if ((roundf(Target_Semitones * 100) / 100) < -12.00f)
					temp_PC = 8;
				else if ((roundf(Target_Semitones * 100) / 100) < -7.00f)
					temp_PC = 7;
				else if ((roundf(Target_Semitones * 100) / 100) < -5.00f)
					temp_PC = 6;
				else if ((roundf(Target_Semitones * 100) / 100) < 0.00f)
					temp_PC = 5;
				else if ((roundf(Target_Semitones * 100) / 100) < -2.00f)
					temp_PC = 4;
				else if ((roundf(Target_Semitones * 100) / 100) < 5.00f)
					temp_PC = 3;
				else if ((roundf(Target_Semitones * 100) / 100) < 7.00f)
					temp_PC = 2;
				else if ((roundf(Target_Semitones * 100) / 100) < 12.00f)
					temp_PC = 1;
				else
					temp_PC = 0;

				temp_CC = static_cast<int>(roundf(Target_Semitones * (127.0f / Digitech::WhammyDT::semiTones.at(temp_PC))));

				// Does the song actually NEED us to do any changes?
				if (temp_CC != 0) {
					SendProgramChange(player, AsMidiByte(temp_PC));
					SendControlChange(player, AsMidiByte(temp_CC));
				}
			}

			/// <summary>
			/// Auto True-Tune with the pedal "Digitech Whammy DT"
			/// </summary>
			/// <param name="TrueTuning_Hertz"> - True Tuning (non-concert pitch)</param>
			void AutoTrueTuning(Player& player, int TrueTuning_Hertz) {

				if (TrueTuning_Hertz < 260)
					TrueTuning_Hertz *= 2;

				if (TrueTuning_Hertz == 440) // A440
					return;


				// Above A440
				else if (TrueTuning_Hertz > 440) {
					SendProgramChange(player, 3); // Leave at +4th
					SendControlChange(player, (char)(TrueTuning_Hertz - 440));
				}

				// Below A440
				else {
					SendProgramChange(player, 4); // Leave at -2nd
					SendControlChange(player, (char)round(1127.43 - (2.56667 * TrueTuning_Hertz)));
				}
			}
		}
		namespace BassWhammy {
			/// <summary>
			/// Auto Tune and True-Tune with the pedal "Digitech Whammy Bass". Made by PoizenJam.
			/// </summary>
			/// <param name="highestTuning"> - Highest tuned string in the current song.</param>
			/// <param name="TrueTuning_Hertz"> - True Tuning (non-concert pitch)</param>
			void AutoTuningAndTrueTuning(Player& player, int highestTuning, float TrueTuning_Hertz) {
				int temp_PC, temp_CC, offset = 0;
				float Target_Hertz, Target_Semitones;

				// Chords Mode Offset
				if (player.chordsMode)
					offset = 42;

				// Find Target Hertz of combined True Tuning and Drop Tuning. If A < 260, double it before calculation.
				if (TrueTuning_Hertz < 260.0f)
					Target_Hertz = (float)(TrueTuning_Hertz * 2.0f * powf(2.0f, (highestTuning / 12.0f)));
				else
					Target_Hertz = (float)(TrueTuning_Hertz * powf(2.0f, (highestTuning / 12.0f)));

				// Convert Target_Hertz to Semitones(relative to A440)
				Target_Semitones = (float)(12.0f * log2(Target_Hertz / 440.0f));

				// Calculate PC (pre-digitech offset) needed to achieve target Semitones. If-Else block :(
				if ((roundf(Target_Semitones * 100) / 100) < -12.00f)
					temp_PC = 10;
				else if ((roundf(Target_Semitones * 100) / 100) < -7.00f)
					temp_PC = 9;
				else if ((roundf(Target_Semitones * 100) / 100) < -5.00f)
					temp_PC = 8;
				else if ((roundf(Target_Semitones * 100) / 100) < -2.00f)
					temp_PC = 7;
				else if ((roundf(Target_Semitones * 100) / 100) < 0.00f)
					temp_PC = 6;
				else if ((roundf(Target_Semitones * 100) / 100) < 2.00f)
					temp_PC = 5;
				else if ((roundf(Target_Semitones * 100) / 100) < 5.00f)
					temp_PC = 4;
				else if ((roundf(Target_Semitones * 100) / 100) < 7.00f)
					temp_PC = 3;
				else if ((roundf(Target_Semitones * 100) / 100) < 12.00f)
					temp_PC = 2;
				else
					temp_PC = 1;

				temp_CC = static_cast<int>(roundf(Target_Semitones * (127.0f / Digitech::BassWhammy::semiTones.at(temp_PC - 1))));

				// Does the song actually NEED us to do any changes?
				if (temp_CC != 0) {
					SendProgramChange(player, AsMidiByte(temp_PC + offset - 1));
					SendControlChange(player, AsMidiByte(temp_CC));
				}
			}
		}
		namespace WhammyFour {
			/// <summary>
			/// Auto Tune and True-Tune with the pedal "Digitech Whammy 4". Whammy 5 Made by PoizenJam, interpolated to Whammy 4 by Ffio.
			/// </summary>
			/// <param name="highestTuning"> - Highest tuned string in the current song.</param>
			/// <param name="TrueTuning_Hertz"> - True Tuning (non-concert pitch)</param>
			void AutoTuningAndTrueTuning(Player& player, int highestTuning, float TrueTuning_Hertz) {
				int temp_PC, temp_CC, offset = 0;
				float Target_Hertz, Target_Semitones;

				// Find Target Hertz of combined True Tuning and Drop Tuning. If A < 260, double it before calculation.
				if (TrueTuning_Hertz < 260.0f)
					Target_Hertz = (float)(TrueTuning_Hertz * 2.0f * powf(2.0f, (highestTuning / 12.0f)));
				else
					Target_Hertz = (float)(TrueTuning_Hertz * powf(2.0f, (highestTuning / 12.0f)));

				// Convert Target_Hertz to Semitones(relative to A440)
				Target_Semitones = (float)(12.0f * log2(Target_Hertz / 440.0f));

				// Calculate PC needed to achieve target Semitones. If-Else block :(
				if ((roundf(Target_Semitones * 100) / 100) < -24.00f)
					temp_PC = 7;
				else if ((roundf(Target_Semitones * 100) / 100) < -12.00f)
					temp_PC = 6;
				else if ((roundf(Target_Semitones * 100) / 100) < 0.00f)
					temp_PC = 5;
				else if ((roundf(Target_Semitones * 100) / 100) < 12.00f)
					temp_PC = 4;
				else
					temp_PC = 3;

				temp_CC = static_cast<int>(roundf(Target_Semitones * (127.0f / Digitech::WhammyFour::semiTones.at(temp_PC - 3))));

				// Does the song actually NEED us to do any changes?
				if (temp_CC != 0) {
					SendProgramChange(player, AsMidiByte(temp_PC + offset - 1));
					SendControlChange(player, AsMidiByte(temp_CC));
				}
			}
		}

		namespace WhammyFive {
			/// <summary>
			/// Auto Tune and True-Tune with the pedal "Digitech Whammy 5". Made by PoizenJam.
			/// </summary>
			/// <param name="highestTuning"> - Highest tuned string in the current song.</param>
			/// <param name="TrueTuning_Hertz"> - True Tuning (non-concert pitch)</param>
			void AutoTuningAndTrueTuning(Player& player, int highestTuning, float TrueTuning_Hertz) {
				int temp_PC;
				int temp_CC;
				int offset = 0;
				float Target_Hertz;
				float Target_Semitones;

				// Chords Mode Offset
				if (player.chordsMode)
					offset = 42;

				// Find Target Hertz of combined True Tuning and Drop Tuning. If A < 260, double it before calculation.
				if (TrueTuning_Hertz < 260.0f)
					Target_Hertz = (float)(TrueTuning_Hertz * 2.0f * powf(2.0f, (highestTuning / 12.0f)));
				else
					Target_Hertz = (float)(TrueTuning_Hertz * powf(2.0f, (highestTuning / 12.0f)));

				// Convert Target_Hertz to Semitones(relative to A440)
				Target_Semitones = (float)(12.0f * log2(Target_Hertz / 440.0f));

				// Calculate PC needed to achieve target Semitones. If-Else block :(
				if ((roundf(Target_Semitones * 100) / 100) < -24.00f)
					temp_PC = 10;
				else if ((roundf(Target_Semitones * 100) / 100) < -12.00f)
					temp_PC = 9;
				else if ((roundf(Target_Semitones * 100) / 100) < -7.00f)
					temp_PC = 8;
				else if ((roundf(Target_Semitones * 100) / 100) < -5.00f)
					temp_PC = 7;
				else if ((roundf(Target_Semitones * 100) / 100) < -2.00f)
					temp_PC = 6;
				else if ((roundf(Target_Semitones * 100) / 100) < 0.00f)
					temp_PC = 5;
				else if ((roundf(Target_Semitones * 100) / 100) < 5.00f)
					temp_PC = 4;
				else if ((roundf(Target_Semitones * 100) / 100) < 7.00f)
					temp_PC = 3;
				else if ((roundf(Target_Semitones * 100) / 100) < 12.00f)
					temp_PC = 2;
				else
					temp_PC = 1;

				temp_CC = static_cast<int>(roundf(Target_Semitones * (127.0f / Digitech::WhammyFive::semiTones.at(temp_PC - 1))));

				// Does the song actually NEED us to do any changes?
				if (temp_CC != 0) {
					SendProgramChange(player, AsMidiByte(temp_PC + offset - 1));
					SendControlChange(player, AsMidiByte(temp_CC));
				}
			}
		}
	}

	namespace Software {
		struct Trigger {
			unsigned char command = 0;
			unsigned char channel = 0;
			unsigned char controller = 0;
			unsigned char reset = 0;
		};

		static Trigger ReadTrigger(const std::string& setting) {
			const auto parts = SplitString(setting, ", ");
			Trigger trigger;
			if (parts.size() < 2)
				return trigger;

			if (parts[1] == "PC")
				trigger.command = programChangeStatus;
			else if (parts[1] == "CC")
				trigger.command = controlChangeStatus;

			trigger.reset = static_cast<unsigned char>(std::clamp(std::atoi(parts[0].c_str()), 0, 127));
			if (parts.size() >= 3)
				trigger.channel = static_cast<unsigned char>(std::clamp(std::atoi(parts[2].c_str()), 0, 15));
			if (parts.size() >= 4)
				trigger.controller = static_cast<unsigned char>(std::clamp(std::atoi(parts[3].c_str()), 0, 127));
			return trigger;
		}

		template<class Key>
		static void LoadMappings(std::map<Key, char>& map, const std::string& setting) {
			for (const auto& entry : SplitString(setting, ", ")) {
				int target = 0;
				int value = 0;
				if (sscanf_s(entry.c_str(), "%d %d", &target, &value) == 2 && value >= 0 && value <= 127)
					map.try_emplace(static_cast<Key>(target), AsMidiByte(value));
			}
		}

		void ReloadSettings(Player& player, const Setup& setup) {
			const auto semitone = ReadTrigger(setup.semitoneSettings);
			player.sendSemitoneCommand = semitone.command;
			player.semiToneShutoffTrigger = semitone.reset;
			player.pedal.PC_Channel = AsMidiByte(semitone.channel);
			player.pedal.CC_Channel = AsMidiByte(semitone.channel);
			player.pedal.CC_Bank = AsMidiByte(semitone.controller);
			LoadMappings(player.semiToneMap, setup.semitoneTriggers);

			const auto reference = ReadTrigger(setup.referenceSettings);
			player.sendTrueTuningCommand = reference.command;
			player.trueTuningShutoffTrigger = reference.reset;
			player.sendTrueTuningChannel = reference.channel;
			player.trueTuningBank = reference.controller;
			LoadMappings(player.trueTuningMap, setup.referenceTriggers);
		}

		void AutoTuning(Player& player, int highestTuning, float reference) {
			if (const auto it = player.semiToneMap.find(AsMidiByte(highestTuning)); it != player.semiToneMap.end()) {
				if (player.sendSemitoneCommand == programChangeStatus)
					player.sentSemitoneInThisSong = SendProgramChange(player, it->second);
				else if (player.sendSemitoneCommand == controlChangeStatus)
					player.sentSemitoneInThisSong = SendControlChange(player, it->second);
			}
			else if (highestTuning != 0)
				LOG_WARNING("(MIDI) No Software Pedal trigger for shift " << highestTuning << std::endl);

			const int hertz = static_cast<int>(reference < 260.f ? reference * 2.f : reference);
			if (hertz == 440)
				return;

			if (const auto it = player.trueTuningMap.find(hertz); it != player.trueTuningMap.end()) {
				const auto channel = AsMidiByte(player.sendTrueTuningChannel);
				if (player.sendTrueTuningCommand == programChangeStatus)
					player.sentTrueTuningInThisSong = SendProgramChange(player, it->second, channel);
				else if (player.sendTrueTuningCommand == controlChangeStatus)
					player.sentTrueTuningInThisSong = SendControlChange(player, it->second, AsMidiByte(player.trueTuningBank), channel);
			}
		}
	}
}
