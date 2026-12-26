/*
 Copyright (c) 2026 Fran6nd, ZeroSpades developers.

 This file is part of ZeroSpades, a fork of OpenSpades.

 ZeroSpades is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 ZeroSpades is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with ZeroSpades.  If not, see <http://www.gnu.org/licenses/>.

 */

#include "Teamplay.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace spades {
	namespace client {
		namespace {
			constexpr std::uint8_t KnownSurfaces =
			  Teamplay::SurfaceWorld | Teamplay::SurfaceMinimap | Teamplay::SurfaceCompass;
			/** What the client chooses where a packet names nothing. */
			constexpr std::uint8_t DefaultSurfaces =
			  Teamplay::SurfaceWorld | Teamplay::SurfaceMinimap;

			std::uint32_t BitsOf(float v) {
				std::uint32_t bits;
				std::memcpy(&bits, &v, 4);
				return bits;
			}
			bool IsFinite(float v) { return (BitsOf(v) >> 23 & 255) != 255; }

			std::uint8_t ResolveSurfaces(std::uint8_t surfaces) {
				return surfaces ? surfaces & KnownSurfaces : DefaultSurfaces;
			}

			template <class T> void Erase(std::vector<T> &list, int playerId) {
				list.erase(std::remove_if(list.begin(), list.end(),
				                          [&](const T &one) { return one.playerId == playerId; }),
				           list.end());
			}
			template <class T> void Set(std::vector<T> &list, T one) {
				if (one.left.Removes()) {
					Erase(list, one.playerId);
					return;
				}
				one.surfaces = ResolveSurfaces(one.surfaces);
				for (T &old : list)
					if (old.playerId == one.playerId) {
						old = std::move(one);
						return;
					}
				list.push_back(std::move(one));
			}
			template <class T> void Expire(std::vector<T> &list, float dt) {
				for (T &one : list)
					if (!one.left.endless)
						one.left.seconds -= dt;
				list.erase(std::remove_if(list.begin(), list.end(),
				                          [](const T &one) {
					                          return !one.left.endless && one.left.seconds <= 0.F;
				                          }),
				           list.end());
			}
		} // namespace

		Teamplay::Duration::Duration(float fromPacket) {
			constexpr std::uint32_t Infinity = 0x7f800000U, Sign = 0x80000000U;
			const std::uint32_t bits = BitsOf(fromPacket);
			endless = bits == Infinity;
			valid = bits <= Infinity || bits == Sign;
			seconds = valid && !endless ? std::fabs(fromPacket) : 0.F;
		}

		bool Teamplay::IsValidPosition(const Vector3 &v) {
			// Somebody on a tower at the top of the map has their eyes above it.
			return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z) && v.x >= 0.F && v.x <= 512.F &&
			       v.y >= 0.F && v.y <= 512.F && v.z >= -64.F && v.z <= 64.F;
		}

		float Teamplay::Ping::GetOpacity() const {
			constexpr float FadeTime = .75F;
			return left.endless ? 1.F : std::max(0.F, std::min(left.seconds / FadeTime, 1.F));
		}

		void Teamplay::ApplyConfig(std::uint8_t newFeatures, float x, float y) {
			features = newFeatures & (FeatureTeamESP | FeaturePing | FeatureCompassHud);
			northX = 0.F;
			northY = -1.F;
			if (!IsFinite(x) || !IsFinite(y))
				return;
			// Only the direction counts, however long it is.
			const float longer = std::max(std::fabs(x), std::fabs(y));
			if (!(longer > 0.F))
				return;
			x /= longer;
			y /= longer;
			const float length = std::sqrt(x * x + y * y);
			northX = x / length;
			northY = y / length;
		}

		float Teamplay::GetBearing(float x, float y) const {
			// y points down on the map, so this is a quarter clockwise from north
			const float eastX = -northY, eastY = northX;
			const float degrees = std::atan2(x * eastX + y * eastY, x * northX + y * northY) *
			                      (180.F / 3.14159265F);
			return degrees < 0.F ? std::min(degrees + 360.F, 359.999F) : degrees;
		}

		void Teamplay::SetPing(Ping ping) { Set(pings, std::move(ping)); }
		void Teamplay::SetMark(Mark mark) { Set(marks, std::move(mark)); }

		const Teamplay::Mark *Teamplay::FindMark(int playerId) const {
			for (const Mark &mark : marks)
				if (mark.playerId == playerId)
					return &mark;
			return nullptr;
		}

		void Teamplay::PlayerSpawned(int playerId) {
			const Mark *const mark = FindMark(playerId);
			if (mark && (mark->flags & MarkFlagClearOnRespawn))
				Erase(marks, playerId);
		}

		void Teamplay::PlayerLeft(int playerId) {
			Erase(marks, playerId);
			Erase(pings, playerId);
		}

		void Teamplay::Update(float dt) {
			for (Ping &ping : pings)
				ping.age += dt;
			Expire(pings, dt);
			Expire(marks, dt);
		}

		void Teamplay::ClearPlaces() {
			pings.clear();
			marks.clear();
		}

		std::string Teamplay::SanitizeReason(const std::string &reason) {
			std::string out;
			for (char c : DropIllFormedUTF8(reason)) {
				if (c == '\n' || c == '\r')
					c = ' ';
				const unsigned char u = static_cast<unsigned char>(c);
				if (u >= 0x20 && u != 0x7f)
					out += c;
			}
			out = TrimSpaces(out);
			if (out.size() > MaxReasonBytes) {
				// not in the middle of a letter
				std::size_t end = MaxReasonBytes;
				while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80)
					end--;
				out = TrimSpaces(out.substr(0, end));
			}
			return out;
		}
	} // namespace client
} // namespace spades
