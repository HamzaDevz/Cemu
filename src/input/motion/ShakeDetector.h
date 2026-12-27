#pragma once
#include <chrono>
#include <cmath>
#include <glm/glm.hpp>

// Recognizes a gamepad that is shaken by hand from its accelerometer: strong jolts that keep turning back. A knock, or
// a gamepad put down, does not turn back often enough, and rumble is too weak.
class ShakeDetector
{
  public:
	using TimePoint = std::chrono::steady_clock::time_point;

	// acceleration is in g and includes gravity
	void update(TimePoint now, const glm::vec3& acceleration)
	{
		using namespace std::chrono_literals;
		constexpr float kJolt = 1.0f;
		constexpr float kGravityTime = 0.5f;
		constexpr int kTurns = 2;

		const float elapsed = std::chrono::duration<float>(now - m_lastUpdate).count();
		m_lastUpdate = now;
		if (elapsed > 1.0f)
			m_gravity = acceleration;
		else
			m_gravity += (acceleration - m_gravity) * (1.0f - std::exp(-elapsed / kGravityTime));

		const glm::vec3 jolt = acceleration - m_gravity;
		if (glm::length(jolt) < kJolt)
			return;
		if (now - m_lastTurn > kMaxTurnTime)
			m_turns = 0;
		else if (glm::dot(jolt, m_direction) >= 0.0f)
			return;
		else
			m_turns++;
		m_direction = jolt;
		m_lastTurn = now;
		if (m_turns >= kTurns)
			m_shakenUntil = now + kMaxTurnTime;
	}

	bool is_shaken(TimePoint now) const { return now < m_shakenUntil; }

  private:
	static constexpr std::chrono::milliseconds kMaxTurnTime{400};

	TimePoint m_lastUpdate{};
	TimePoint m_lastTurn{};
	TimePoint m_shakenUntil{};
	glm::vec3 m_gravity{};
	glm::vec3 m_direction{};
	int m_turns = 0;
};
