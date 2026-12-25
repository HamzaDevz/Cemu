#include "AndroidInputHelpers.h"

#include "input/api/Android/ControllerManager.h"
#include "Cafe/HW/Latte/Core/LatteOverlay.h"
#include "input/ControllerFactory.h"
#include "input/emulated/ClassicController.h"
#include "input/emulated/ProController.h"
#include "input/emulated/WiimoteController.h"

#include <android/keycodes.h>

ControllerPtr CreateDefaultDeviceController()
{
	auto controller = ControllerFactory::CreateController(InputAPI::Device, "device", "device");
	controller->set_use_motion(true);
	return controller;
}

// The handheld's own pad reports Nintendo face buttons (A on the right) under this name, and Xbox ones (A at the
// bottom) like other gamepads when Android is set to an Xbox pad.
static bool HasNintendoFaces(std::string_view name)
{
	return name == "Odin Controller";
}

// Copying mappings between both kinds swaps A/B and X/Y so that each button keeps its place.
static uint64 SamePlaceButton(uint64 button, bool swapFaces)
{
	if (!swapFaces)
		return button;
	switch (button)
	{
	case AKEYCODE_BUTTON_A: return AKEYCODE_BUTTON_B;
	case AKEYCODE_BUTTON_B: return AKEYCODE_BUTTON_A;
	case AKEYCODE_BUTTON_X: return AKEYCODE_BUTTON_Y;
	case AKEYCODE_BUTTON_Y: return AKEYCODE_BUTTON_X;
	default: return button;
	}
}

// The GamePad and the Pro Controller have the same buttons under different ids. Returns 0 for a button target lacks.
static uint64 SameButton(uint64 mapping, EmulatedController::Type source, EmulatedController::Type target)
{
	if (source == EmulatedController::Type::VPAD && target == EmulatedController::Type::Pro)
	{
		if (mapping == VPADController::kButtonId_Home)
			return ProController::kButtonId_Home;
		if (mapping > VPADController::kButtonId_StickR_Right)
			return 0;
		return mapping >= VPADController::kButtonId_Up ? mapping - VPADController::kButtonId_Up + ProController::kButtonId_Up : mapping;
	}
	return mapping;
}

// Maps controller to every mapping that source has on sourceController, with the same settings. Replaces
// sourceController when target is source.
static void CopyMappings(const EmulatedControllerPtr& target, const EmulatedControllerPtr& source, const ControllerPtr& sourceController, const ControllerPtr& controller)
{
	const bool swapFaces = HasNintendoFaces(sourceController->display_name()) != HasNintendoFaces(controller->display_name());
	std::vector<std::pair<uint64, uint64>> mappings;
	for (uint64 mapping = 0; mapping <= source->get_highest_mapping_id(); mapping++)
	{
		const uint64 targetMapping = SameButton(mapping, source->type(), target->type());
		if (targetMapping != 0 && source->get_mapping_controller(mapping) == sourceController)
			mappings.emplace_back(targetMapping, SamePlaceButton(source->get_mapping_button(mapping), swapFaces));
	}
	if (target == source)
		target->remove_controller(sourceController);
	controller->set_settings(sourceController->get_settings());
	target->add_controller(controller);
	for (const auto& [mapping, button] : mappings)
		target->set_mapping(mapping, controller, button);
}

namespace
{
	// The gamepad a player had when it went away, also while another one stands in for it. The latest to go have the
	// highest order.
	struct LostGamepad
	{
		std::string descriptor;
		std::string name;
		uint32 order;
	};
	std::array<std::optional<LostGamepad>, InputManager::kMaxController> s_lostGamepads;

	// When each connected Android input device showed up
	std::unordered_map<sint32, std::chrono::steady_clock::time_point> s_gamepadsSeen;

	// Players and the connected gamepad each one plays with
	struct AndroidPlayers
	{
		std::vector<ControllerManager::ControllerInfo> gamepads = ControllerManager::instance().get_controllers();
		std::array<EmulatedControllerPtr, InputManager::kMaxController> players;

		AndroidPlayers()
		{
			for (size_t i = 0; i < players.size(); i++)
				players[i] = InputManager::instance().get_controller(i);
		}

		bool isConnected(const ControllerPtr& controller) const
		{
			return controller->api() == InputAPI::Android && std::ranges::any_of(gamepads, [&](const auto& gamepad) {
				return gamepad.descriptor == controller->uuid() && gamepad.name == controller->display_name();
			});
		}

		ControllerPtr androidController(size_t player) const
		{
			if (!players[player])
				return {};
			auto controllers = players[player]->get_controllers();
			auto it = std::ranges::find_if(controllers, [&](const auto& c) { return isConnected(c); });
			if (it == controllers.end())
				it = std::ranges::find(controllers, InputAPI::Android, &ControllerBase::api);
			return it != controllers.end() ? *it : nullptr;
		}

		ControllerPtr holder(size_t player) const
		{
			auto controller = androidController(player);
			return controller && isConnected(controller) ? controller : nullptr;
		}

		bool isUsed(std::string_view descriptor) const
		{
			for (size_t i = 0; i < players.size(); i++)
			{
				if (auto controller = holder(i); controller && controller->uuid() == descriptor)
					return true;
			}
			return false;
		}

		// The handheld's own pad, which gives player 1 up to any gamepad that joins
		const ControllerManager::ControllerInfo* builtIn() const
		{
			auto it = std::ranges::find_if(gamepads, &ControllerManager::ControllerInfo::isBuiltIn);
			return it != gamepads.end() ? &*it : nullptr;
		}

		bool isBuiltIn(const ControllerPtr& controller) const
		{
			const auto* gamepad = builtIn();
			return gamepad && controller->uuid() == gamepad->descriptor;
		}

		// Binds gamepad to player in place of its Android controller, or mapped like player 1 when it has none: as
		// a Pro Controller if player 1 has the GamePad, of which there is only one. Not saved: the profiles keep
		// their own gamepad, so borrowed gamepads do not pile up in them.
		bool assign(size_t player, const ControllerManager::ControllerInfo& gamepad)
		{
			auto controller = ControllerFactory::CreateController(InputAPI::Android, gamepad.descriptor, gamepad.name);
			// Calibrated now, before the press that claims it is applied: buttons held when a controller calibrates
			// stay masked, so calibrating mid-press would leave that button dead
			controller->calibrate();
			if (auto current = androidController(player))
			{
				CopyMappings(players[player], players[player], current, controller);
			}
			else
			{
				auto first = androidController(0);
				if (player == 0 || !first || players[player])
					return false;
				const auto type = players[0]->type();
				auto& manager = EmulatedControllerManager::GetController(player);
				manager.SetType(type == EmulatedController::Type::VPAD ? EmulatedController::Type::Pro : type);
				players[player] = manager.GetControllerPtr();
				if (!players[player])
					return false;
				CopyMappings(players[player], players[0], first, controller);
			}
			s_lostGamepads[player].reset();
			cemuLog_log(LogType::Force, "Input: {} plays as player {} ({})", gamepad.name, player + 1, gamepad.descriptor);
			if (!gamepad.isBuiltIn)
				LatteOverlay_pushNotification(fmt::format("Joueur {} : {}", player + 1, gamepad.name), 3000);
			return true;
		}
	};
} // namespace

// Called on each change of the connected gamepads, so that AssignAndroidControllers, called once they settle, knows in
// which order they came and went.
void TrackAndroidControllers()
{
	AndroidPlayers state;
	std::erase_if(s_gamepadsSeen, [&](const auto& seen) { return std::ranges::find(state.gamepads, seen.first, &ControllerManager::ControllerInfo::id) == state.gamepads.end(); });
	for (const auto& gamepad : state.gamepads)
		s_gamepadsSeen.try_emplace(gamepad.id, std::chrono::steady_clock::now());

	static uint32 s_order = 0;
	for (size_t i = 0; i < state.players.size(); i++)
	{
		auto controller = state.androidController(i);
		if (controller && !state.isConnected(controller) && !s_lostGamepads[i])
			s_lostGamepads[i] = LostGamepad{controller->uuid(), controller->display_name(), ++s_order};
	}
}

// Rebinds players whose gamepad went away to an unused one of the same name that just showed up:
// - Profiles store the Android device descriptor, which is not stable: devices sharing vendor/product ids without a
//   unique id (the Odin 3's "Odin Controller" and "ODIN Station Virtual Mouse") get the same hash plus a
//   registration-order nonce, so they swap descriptors and the profile ends up bound to the mouse.
// - AYN's mapping service hides one gamepad behind a copy of its own, and moves on to another gamepad when that one
//   leaves: the copy stands in for the last gamepad that went away, until it is back.
// Player 1 goes back to the handheld's own pad when its gamepad went away; other gamepads join with a button press
// (ClaimAndroidController).
void AssignAndroidControllers()
{
	constexpr auto kNewGamepadTime = std::chrono::seconds(2);
	AndroidPlayers state;
	auto& players = state.players;
	static bool s_firstTime = true;
	const bool firstTime = std::exchange(s_firstTime, false);
	if (firstTime)
	{
		// Saved players 2 and up would keep a place for gamepads that no one may be playing with. Those that joining
		// would set up the same anyway leave it to the gamepads that join; the others keep their type and mappings.
		const auto joinType = players[0] && players[0]->type() != EmulatedController::Type::VPAD ? players[0]->type() : EmulatedController::Type::Pro;
		for (size_t i = 1; i < players.size(); i++)
		{
			auto controller = state.androidController(i);
			if (controller && (players[i]->type() == joinType || state.isBuiltIn(controller)))
			{
				EmulatedControllerManager::GetController(i).Release();
				players[i].reset();
				s_lostGamepads[i].reset();
			}
		}
	}

	auto rebind = [&](size_t player, const ControllerManager::ControllerInfo& gamepad) {
		CopyMappings(players[player], players[player], state.androidController(player), ControllerFactory::CreateController(InputAPI::Android, gamepad.descriptor, gamepad.name));
		// Gamepads that stand in for another one are not saved
		if (gamepad.isBuiltIn)
			InputManager::instance().save(player);
		cemuLog_log(LogType::Force, "Input: player {} rebound to {} ({})", player + 1, gamepad.name, gamepad.descriptor);
	};

	std::vector<size_t> lostPlayers;
	for (size_t i = 0; i < players.size(); i++)
	{
		auto& lost = s_lostGamepads[i];
		if (!lost)
			continue;
		auto controller = state.androidController(i);
		auto gamepad = std::ranges::find_if(state.gamepads, [&](const auto& g) { return g.descriptor == lost->descriptor && g.name == lost->name; });
		if (!controller || controller->uuid() == lost->descriptor && gamepad != state.gamepads.end())
		{
			lost.reset();
		}
		else if (gamepad != state.gamepads.end() && !state.isUsed(gamepad->descriptor))
		{
			rebind(i, *gamepad);
			lost.reset();
		}
		else if (!state.isConnected(controller))
		{
			lostPlayers.push_back(i);
		}
	}

	std::ranges::sort(lostPlayers, std::greater{}, [](size_t player) { return s_lostGamepads[player]->order; });
	for (size_t player : lostPlayers)
	{
		auto gamepad = std::ranges::find_if(state.gamepads, [&](const auto& g) {
			if (g.name != s_lostGamepads[player]->name || state.isUsed(g.descriptor))
				return false;
			if (g.isBuiltIn)
				return player == 0;
			// At the start of a game, whoever presses first is player 1
			return !firstTime && std::chrono::steady_clock::now() - s_gamepadsSeen[g.id] < kNewGamepadTime;
		});
		if (gamepad != state.gamepads.end())
			rebind(player, *gamepad);
	}

	// The handheld's own pad leaves any other player it holds to take player 1
	if (const auto* builtIn = state.builtIn(); builtIn && players[0] && !state.holder(0))
	{
		for (size_t i = 1; i < players.size(); i++)
		{
			if (auto holder = state.holder(i); holder && holder->uuid() == builtIn->descriptor)
				players[i]->remove_controller(holder);
		}
		state.assign(0, *builtIn);
	}
}

bool IsAndroidControllerPlaying(std::string_view descriptor)
{
	return AndroidPlayers().isUsed(descriptor);
}

// Like a Switch, a gamepad that plays for no one joins on a button press: as player 1 if the handheld's own pad or no
// gamepad holds it, else as the first free player. The handheld's own pad takes player 1 back when no one else plays.
// Returns whether the gamepad joined.
bool ClaimAndroidController(std::string_view descriptor)
{
	AndroidPlayers state;
	auto gamepad = std::ranges::find(state.gamepads, descriptor, &ControllerManager::ControllerInfo::descriptor);
	if (gamepad == state.gamepads.end() || state.isUsed(descriptor))
		return false;
	const bool builtIn = gamepad->isBuiltIn;
	bool othersFree = true;
	for (size_t i = 1; i < state.players.size(); i++)
		othersFree = othersFree && !state.holder(i);
	if (builtIn && othersFree)
		return state.assign(0, *gamepad);
	for (size_t i = 0; i < state.players.size(); i++)
	{
		auto holder = state.holder(i);
		if (!holder || (!builtIn && state.isBuiltIn(holder)))
			return state.assign(i, *gamepad);
	}
	return false;
}

// Leaving the dock hands player 1 back to the handheld's own pad, as on a Switch
void ReturnPlayerOneToBuiltIn()
{
	AndroidPlayers state;
	const auto* builtIn = state.builtIn();
	if (!builtIn || !state.players[0])
		return;
	auto holder = state.holder(0);
	if (!holder || holder->uuid() != builtIn->descriptor)
		state.assign(0, *builtIn);
}

EmulatedControllerManager::EmulatedControllerManager(size_t index) : m_index(index)
{
	m_emulatedController = InputManager::instance().get_controller(m_index);
}

EmulatedControllerManager& EmulatedControllerManager::GetController(size_t index)
{
	auto& controller = s_emulatedControllers.at(index);

	if (!controller)
	{
		controller = std::unique_ptr<EmulatedControllerManager>(new EmulatedControllerManager(index));
	}

	return *controller;
}

void EmulatedControllerManager::SetButtonValue(uint64 mappingId, bool value)
{
	if (!m_emulatedController)
	{
		return;
	}

	m_emulatedController->setButtonValue(mappingId, value);
}

void EmulatedControllerManager::SetAxisValue(uint64 mappingId, float value)
{
	if (!m_emulatedController)
	{
		return;
	}

	m_emulatedController->setAxisValue(mappingId, value);
}

void EmulatedControllerManager::SetType(EmulatedController::Type type)
{
	if (m_emulatedController && m_emulatedController->type() == type)
	{
		return;
	}

	m_emulatedController = InputManager::instance().set_controller(m_index, type);
}

void EmulatedControllerManager::SetMapping(uint64 mappingId, ControllerPtr controller, uint64 buttonId)
{
	if (!m_emulatedController || !controller)
	{
		return;
	}

	const auto& controllers = m_emulatedController->get_controllers();
	auto controllerIt = std::find_if(controllers.begin(), controllers.end(), [&](const ControllerPtr& c) { return c->api() == controller->api() && c->uuid() == controller->uuid(); });
	if (controllerIt == controllers.end())
		m_emulatedController->add_controller(controller);
	else
		controller = *controllerIt;
	m_emulatedController->set_mapping(mappingId, controller, buttonId);
}

std::optional<std::string> EmulatedControllerManager::GetMapping(uint64 mapping) const
{
	if (!m_emulatedController)
		return {};
	auto controller = m_emulatedController->get_mapping_controller(mapping);
	if (!controller)
		return {};
	auto mappingName = m_emulatedController->get_mapping_name(mapping);
	return fmt::format("{}: {}", controller->display_name(), mappingName);
}

std::map<uint64, std::string> EmulatedControllerManager::GetMappings() const
{
	if (!m_emulatedController)
		return {};

	std::map<uint64, std::string> mappings;
	EmulatedController::Type type = m_emulatedController->type();
	uint64 mapping = 0;
	uint64 maxMapping = 0;

	if (type == EmulatedController::Type::VPAD)
	{
		mapping = VPADController::ButtonId::kButtonId_A;
		maxMapping = VPADController::ButtonId::kButtonId_Max;
	}
	else if (type == EmulatedController::Type::Pro)
	{
		mapping = ProController::ButtonId::kButtonId_A;
		maxMapping = ProController::ButtonId::kButtonId_Max;
	}
	else if (type == EmulatedController::Type::Classic)
	{
		mapping = ClassicController::ButtonId::kButtonId_A;
		maxMapping = ClassicController::ButtonId::kButtonId_Max;
	}
	else if (type == EmulatedController::Type::Wiimote)
	{
		mapping = WiimoteController::ButtonId::kButtonId_A;
		maxMapping = WiimoteController::ButtonId::kButtonId_Max;
	}

	for (; mapping < maxMapping; mapping++)
	{
		if (auto mappingName = GetMapping(mapping))
		{
			mappings[mapping] = *mappingName;
		}
	}

	return mappings;
}

void EmulatedControllerManager::SetDisabled()
{
	InputManager::instance().delete_controller(m_index, true);
	m_emulatedController.reset();
}

void EmulatedControllerManager::Release()
{
	InputManager::instance().delete_controller(m_index);
	m_emulatedController.reset();
}

EmulatedControllerPtr EmulatedControllerManager::GetControllerPtr() const
{
	return m_emulatedController;
}

void EmulatedControllerManager::ClearMapping(uint64 mapping)
{
	if (!m_emulatedController)
	{
		return;
	}

	m_emulatedController->delete_mapping(mapping);
}
