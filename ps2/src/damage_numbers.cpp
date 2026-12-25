// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "damage_numbers.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "ui.h"

using spades::MakeVector3;

namespace ps2 {
	void DamageNumbers::Add(int playerId, int amount, spades::Vector3 position) {
		constexpr int Most = 99999;
		amount = std::max(-Most, std::min(amount, Most));
		if (!amount)
			return;
		auto number = std::find_if(numbers.begin(), numbers.end(), [&](const Number &n) {
			return !n.complete && n.playerId == playerId && (n.amount < 0) == (amount < 0);
		});
		if (number == numbers.end()) {
			const auto some = [] { return (spades::SampleRandomFloat() * 2.f - 1.f) * 4.f; };
			const float x = some(), y = some();
			numbers.push_back({playerId, 0, position, MakeVector3(x, y, -2.f), 0.f, 0.f, false});
			number = numbers.end() - 1;
		}
		number->amount = std::max(-Most, std::min(number->amount + amount, Most));
		const bool critical = number->amount >= Critical;
		if (critical)
			number->velocity = MakeVector3(0.f, 0.f, -2.f);
		number->timeLeft = critical ? 2.f : 1.5f;
	}

	void DamageNumbers::Update(float dt) {
		for (Number &n : numbers) {
			n.position += n.velocity * dt;
			n.age += dt;
			n.timeLeft -= dt;
			n.complete = true;
		}
		numbers.erase(std::remove_if(numbers.begin(), numbers.end(),
		                             [](const Number &n) { return n.timeLeft <= 0.f; }),
		              numbers.end());
	}

	void DamageNumbers::Draw(Gfx &gfx, const Camera &cam, bool wide) const {
		for (const Number &n : numbers) {
			const spades::Vector3 v = cam.ToView(n.position);
			if (v.z < 0.2f)
				continue;
			float x, y;
			cam.ViewToScreen(v, x, y);
			if (x < 0.f || x > ViewW || y < 0.f || y > ViewH)
				continue;
			const auto part = [](float value) { return static_cast<uint32_t>(value * 128.f); };
			const uint32_t alpha = part(std::min(n.timeLeft, 1.f));
			uint32_t color;
			if (n.amount < 0) {
				color = RGBA(part(.3f), part(1.f), part(.3f), alpha);
			} else if (n.amount >= Critical) {
				const float pulse = sinf(n.age * 10.f) * 0.5f + 0.5f;
				color = RGBA(part(1.f), part(pulse * 0.8f), part(pulse * 0.2f), alpha);
			} else {
				color = RGBA(part(1.f), part(1.f - n.amount / static_cast<float>(Critical)), 0, alpha);
			}
			const std::string text = n.amount < 0 ? "+" + std::to_string(-n.amount)
			                                      : std::to_string(n.amount);
			x = floorf(x);
			gfx.SetSqueeze(wide ? WideSqueeze : 1.f, x);
			DrawTextCentered(gfx, x, floorf(y) - 8.f, text.c_str(), color);
		}
	}
} // namespace ps2
