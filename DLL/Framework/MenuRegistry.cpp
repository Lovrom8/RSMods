#include "MenuRegistry.hpp"

#include <algorithm>
#include <mutex>
#include <utility>

namespace Framework {
	struct MenuRegistry::Impl {
		mutable std::mutex mutex;
		std::vector<MenuEntry> entries;
		std::vector<FontLoad> pendingFonts;
		std::vector<const IMod*> loadedFontOwners; // Taken once; never cleared, like the atlas.
		std::unordered_map<const IMod*, Availability> ownerAvailability;
		bool hasAvailabilitySnapshot = false;

		std::vector<MenuEntry>::iterator Find(const IMod* owner, const std::string& id) {
			return std::find_if(entries.begin(), entries.end(),
				[&](const MenuEntry& e) { return e.owner == owner && e.id == id; });
		}
	};

	MenuRegistry::MenuRegistry() : impl(std::make_unique<Impl>()) {}
	MenuRegistry::~MenuRegistry() = default;

	void MenuRegistry::Register(const IMod* owner, std::string id, std::string title, int order,
		MenuDrawFn drawFn, Availability availability, bool standaloneWindow, bool playerFacing) {
		Upsert(MenuEntry{ owner, std::move(id), std::move(title), order, availability, std::move(drawFn),
			standaloneWindow, playerFacing, false });
	}

	void MenuRegistry::RegisterOverlay(const IMod* owner, std::string id, int order, MenuDrawFn drawFn) {
		std::string title = id;
		Upsert(MenuEntry{ owner, std::move(id), std::move(title), order, Availability::Active, std::move(drawFn),
			true, true, true });
	}

	void MenuRegistry::RegisterFonts(const IMod* owner, FontLoadFn fn) {
		std::lock_guard<std::mutex> lock(impl->mutex);

		// The atlas keeps a loaded owner's fonts for good, so a retried mod re-running OnInitialize adds nothing.
		if (std::ranges::find(impl->loadedFontOwners, owner) != impl->loadedFontOwners.end()) return;

		auto it = std::find_if(impl->pendingFonts.begin(), impl->pendingFonts.end(),
			[owner](const FontLoad& load) { return load.owner == owner; });
		if (it == impl->pendingFonts.end())
			impl->pendingFonts.push_back(FontLoad{ owner, std::move(fn) });
		else
			it->fn = std::move(fn);
	}

	std::vector<FontLoad> MenuRegistry::TakePendingFonts() {
		std::lock_guard<std::mutex> lock(impl->mutex);
		for (const auto& load : impl->pendingFonts) impl->loadedFontOwners.push_back(load.owner);
		return std::exchange(impl->pendingFonts, {});
	}

	void MenuRegistry::Upsert(MenuEntry entry) {
		std::lock_guard<std::mutex> lock(impl->mutex);

		auto it = impl->Find(entry.owner, entry.id);
		if (it == impl->entries.end()) {
			impl->entries.push_back(std::move(entry));
		}
		else {
			*it = std::move(entry);
		}
	}

	void MenuRegistry::RemoveMod(const IMod* owner) {
		std::lock_guard<std::mutex> lock(impl->mutex);
		std::erase_if(impl->entries, [owner](const MenuEntry& e) { return e.owner == owner; });
		std::erase_if(impl->pendingFonts, [owner](const FontLoad& load) { return load.owner == owner; });
		impl->ownerAvailability.erase(owner);
	}

	void MenuRegistry::PublishAvailability(std::unordered_map<const IMod*, Availability> availability) {
		std::lock_guard<std::mutex> lock(impl->mutex);
		impl->ownerAvailability = std::move(availability);
		impl->hasAvailabilitySnapshot = true;
	}

	void MenuRegistry::Deactivate(const IMod* owner) {
		std::lock_guard<std::mutex> lock(impl->mutex);

		const auto found = impl->ownerAvailability.find(owner);
		if (found != impl->ownerAvailability.end())
			found->second = Availability::Initialized;
	}

	std::vector<MenuEntry> MenuRegistry::GetEntries() const {
		std::vector<MenuEntry> out;
		{
			std::lock_guard<std::mutex> lock(impl->mutex);
			out.reserve(impl->entries.size());
			for (const auto& entry : impl->entries) {
				if (!entry.owner) {
					out.push_back(entry);
					continue;
				}

				if (impl->hasAvailabilitySnapshot) {
					auto it = impl->ownerAvailability.find(entry.owner);
					if (it != impl->ownerAvailability.end()) {
						if (entry.availability == Availability::Initialized) {
							out.push_back(entry);
						}
						else if (entry.availability == Availability::Active && it->second == Availability::Active) {
							out.push_back(entry);
						}
					}
				}
				else {
					out.push_back(entry);
				}
			}
		}

		std::stable_sort(out.begin(), out.end(), [](const MenuEntry& a, const MenuEntry& b) {
			if (a.order != b.order) return a.order < b.order;
			return a.title < b.title;
		});

		return out;
	}

	MenuRegistry& Menus() {
		static MenuRegistry instance;
		return instance;
	}
}
