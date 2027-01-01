// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "team_marks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <Client/CTFGameMode.h>
#include <Client/IGameMode.h>
#include <Client/TCGameMode.h>

#include "assets.h"
#include "language.h"
#include "ui.h"

using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::CTFGameMode;
using spades::client::IGameMode;
using spades::client::Player;
using spades::client::TCGameMode;
using spades::client::Teamplay;
using spades::client::World;

namespace ps2 {
	namespace {
		constexpr float MiddleX = ViewW * .5f, MiddleY = ViewH * .5f;

		float Clamp(float v, float low, float high) { return std::max(low, std::min(v, high)); }
		float Smooth(float v) {
			v = Clamp(v, 0.f, 1.f);
			return v * v * (3.f - 2.f * v);
		}
		uint32_t ToColor(IntVector3 c, float opacity) {
			return RGBA(c.x * 128 / 255, c.y * 128 / 255, c.z * 128 / 255,
			            static_cast<uint32_t>(Clamp(opacity, 0.f, 1.f) * 128.f));
		}
		/** Teams can have dark colours, which one would not see in front of the world. */
		IntVector3 Lighter(IntVector3 c) {
			return IntVector3((c.x + 255) / 2, (c.y + 255) / 2, (c.z + 255) / 2);
		}

		/** With a shadow, because it has to be readable in front of the sky as well. */
		void DrawLabel(Gfx &gfx, float centerX, float y, const std::string &text, IntVector3 color,
		               float opacity) {
			DrawTextCentered(gfx, centerX + 1.f, y + 1.f, text.c_str(),
			                 ToColor(IntVector3(0, 0, 0), opacity * .7f));
			DrawTextCentered(gfx, centerX, y, text.c_str(), ToColor(color, opacity));
		}

		void DrawStroke(Gfx &gfx, float ax, float ay, float bx, float by, float width,
		                uint32_t color) {
			const float dx = bx - ax, dy = by - ay, length = sqrtf(dx * dx + dy * dy);
			const float nx = -dy / length * width * .5f, ny = dx / length * width * .5f;
			const float xy[8] = {ax + nx, ay + ny, bx + nx, by + ny,
			                     ax - nx, ay - ny, bx - nx, by - ny};
			gfx.ImageQuad(xy, LineRect.x + 1.f, LineRect.y, LineRect.w - 2.f, LineRect.h, color,
			              false);
		}

		float FromMiddle(float x, float y) {
			return sqrtf((x - MiddleX) * (x - MiddleX) + (y - MiddleY) * (y - MiddleY));
		}
	} // namespace

	void TeamMarks::Update(float dt) {
		time += dt;
		state.Update(dt);
	}

	bool TeamMarks::IsInTeam(const Viewer &viewer, Player &player) const {
		return viewer.showTeam && state.CanShowTeam() && viewer.player &&
		       &player != viewer.player && !viewer.player->IsSpectator() &&
		       viewer.player->GetTeamId() == player.GetTeamId();
	}

	Player *TeamMarks::FindMarked(const Viewer &viewer, const Teamplay::Mark &mark) const {
		if (mark.playerId >= static_cast<int>(viewer.world.GetNumPlayerSlots()))
			return nullptr;
		auto player = viewer.world.GetPlayer(static_cast<unsigned int>(mark.playerId));
		return player && player->IsAlive() && !player->IsSpectator() && &*player != viewer.player
		         ? &*player
		         : nullptr;
	}

	IntVector3 TeamMarks::GetColor(const Viewer &viewer, Player &player,
	                               const Teamplay::Mark &mark) const {
		return IsInTeam(viewer, player) && fmodf(time, 1.f) >= .5f
		         ? viewer.world.GetTeam(player.GetTeamId()).color
		         : mark.color;
	}

	void TeamMarks::DrawBodies(Gfx &gfx, const Viewer &viewer, const Bodies &bodies,
	                           const Atmosphere &atmosphere) const {
		ModelRenderer renderer(viewer.cam, atmosphere);
		for (const Teamplay::Mark &mark : state.GetMarks()) {
			Player *const player =
			  (mark.surfaces & Teamplay::SurfaceWorld) ? FindMarked(viewer, mark) : nullptr;
			if (!player)
				continue;
			bodies.DrawBody(renderer, viewer.cam, viewer.world, *player);
			renderer.Flatten(GetColor(viewer, *player, mark));
		}
		gfx.Outline(renderer.Get());
		renderer.Clear();
	}

	void TeamMarks::DrawArrow(Gfx &gfx, const Viewer &viewer, Player &player, IntVector3 color,
	                          bool alwaysNamed, const std::string *reason, bool named) const {
		// above the helmet, wherever they look
		const Vector3 v = viewer.cam.ToView(player.GetEye() - MakeVector3(0.f, 0.f, .95f));
		if (v.z < .5f)
			return;
		float x, y;
		viewer.cam.ViewToScreen(v, x, y);
		if (x < -20.f || y < -20.f || x > ViewW + 20.f || y > ViewH + 40.f)
			return;
		x = floorf(x);
		y = floorf(y);
		gfx.SetSqueeze(viewer.wide ? WideSqueeze : 1.f, x);

		const float fromMiddle = FromMiddle(x, y);
		// nothing should be in the way of a shot
		float opacity = alwaysNamed ? .95f : .75f;
		opacity *= 1.f - .8f * viewer.aimDownState * (1.f - Smooth((fromMiddle - 14.f) / 30.f));
		constexpr float Width = 7.f, Height = 5.f;
		for (int i = 0; i < 2; i++) {
			const float w = i ? 2.6f : 4.4f;
			const uint32_t c = i ? ToColor(color, opacity) : ToColor(IntVector3(0, 0, 0), .6f * opacity);
			DrawStroke(gfx, x - Width, y - Height, x, y, w, c);
			DrawStroke(gfx, x + Width, y - Height, x, y, w, c);
		}

		y -= Height + 3.f;
		// The names of a whole team would cover the picture. Those that are close, or in front
		// of one's eyes, are enough.
		if (!alwaysNamed)
			opacity *= std::max(Smooth((20.f - v.z) / 6.f), Smooth((90.f - fromMiddle) / 40.f));
		if (opacity < .03f)
			return;
		// For a player that the server has marked, it decides about the name, not our settings.
		if (named && (alwaysNamed || viewer.nameTags == Settings::NamesOn)) {
			y -= TextHeight - 2.f;
			DrawLabel(gfx, x, y, FitText(PlainText(player.GetName()), 160.f), Lighter(color), opacity);
		}
		if (reason && !reason->empty()) {
			y -= TextHeight - 2.f;
			DrawLabel(gfx, x, y, FitText(PlainText(*reason), 240.f), Lighter(color), opacity);
		}
	}

	void TeamMarks::DrawPing(Gfx &gfx, const Viewer &viewer, const Teamplay::Ping &ping) const {
		// TVs may cut off the edge of the picture
		constexpr float Size = 9.f, MarginX = 40.f, Top = 96.f, Bottom = ViewH - 56.f;
		const Vector3 v = viewer.cam.ToView(ping.position);
		float x = 0.f, y = 0.f;
		bool inPicture = false;
		if (v.z > .1f) {
			viewer.cam.ViewToScreen(v, x, y);
			inPicture = x >= MarginX && x <= ViewW - MarginX && y >= Top && y <= Bottom;
		} else {
			// behind: where to turn
			x = v.x < 0.f ? 0.f : ViewW;
			y = MiddleY;
		}
		x = floorf(Clamp(x, MarginX, ViewW - MarginX));
		y = floorf(Clamp(y, Top, Bottom));
		float opacity = ping.GetOpacity();
		// Whoever looks at it wants to see what is there.
		if (inPicture)
			opacity *= 1.f - (.8f + .15f * viewer.aimDownState) *
			                   (1.f - Smooth((FromMiddle(x, y) - Size * .5f) / Size));

		gfx.SetSqueeze(viewer.wide ? WideSqueeze : 1.f, x);
		DrawDiamond(gfx, x, y, Size, ping.color, opacity, ping.age);

		std::string text;
		if (ping.playerId != Teamplay::ServerId &&
		    ping.playerId < static_cast<int>(viewer.world.GetNumPlayerSlots())) {
			auto player = viewer.world.GetPlayer(static_cast<unsigned int>(ping.playerId));
			if (player)
				text = PlainText(player->GetName());
		}
		if (!ping.reason.empty())
			text += (text.empty() ? "" : ": ") + PlainText(ping.reason);
		text = FitText(text, 200.f);
		if (!inPicture)
			text += (text.empty() ? "[" : " [") +
			        std::to_string(static_cast<int>(v.GetLength() + .5f)) + "]";
		if (text.empty())
			return;
		// all of it stays in the picture
		const float half = TextWidth(text.c_str()) * .5f;
		DrawLabel(gfx, floorf(Clamp(x, 24.f + half, ViewW - 24.f - half)), y + Size + 3.f, text,
		          Lighter(ping.color), opacity);
	}

	/** `Client::DrawCompassBar` */
	void TeamMarks::DrawCompass(Gfx &gfx, const Viewer &viewer) const {
		constexpr float Width = 280.f, Left = MiddleX - Width * .5f, Range = 120.f;
		constexpr float Bottom = CompassTop + CompassHeight;
		static const char *const names[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
		gfx.SetSqueeze(viewer.wide ? WideSqueeze : 1.f, MiddleX);
		const float heading = floorf(state.GetBearing(viewer.cam.cosYaw, viewer.cam.sinYaw) + .5f);

		// darker towards the ends of the line below
		for (int i = 0; i < 3; i++)
			gfx.Rect(Left + i * 14.f, CompassTop, Width - i * 28.f, CompassHeight, RGBA(0, 0, 0, 18));
		gfx.Rect(Left, Bottom, Width, 1.f, RGBA(128, 128, 128, 90));

		/** Where on the bar this direction is. Returns how well one sees it, or 0. */
		auto locate = [&](float bearing, float &x) {
			float apart = bearing - heading;
			apart -= floorf(apart / 360.f + .5f) * 360.f;
			x = floorf(MiddleX + apart * (Width / Range) + .5f);
			return Clamp((Range * .48f - fabsf(apart)) / (Range * .06f), 0.f, 1.f);
		};
		auto towards = [&](const Vector3 &place, float &x) {
			return locate(state.GetBearing(place.x - viewer.position.x, place.y - viewer.position.y),
			              x);
		};
		const IntVector3 white(255, 255, 255);

		float x;
		for (int degrees = 0; degrees < 360; degrees += 5) {
			const float seen = locate(static_cast<float>(degrees), x);
			if (seen <= 0.f)
				continue;
			const bool main = degrees % 45 == 0;
			const float height = main ? 9.f : 5.f;
			gfx.Rect(x, Bottom - height, 1.f, height, ToColor(white, seen * (main ? .5f : .7f)));
			if (main)
				DrawTextCentered(gfx, x, CompassTop + 1.f, Tr(names[degrees / 45]), ToColor(white, seen));
			else if (degrees % 45 == 25)
				DrawTextCentered(gfx, x, CompassTop + 1.f, std::to_string(degrees).c_str(),
				                 ToColor(white, seen * .45f));
		}
		DrawLabel(gfx, MiddleX, Bottom + 2.f, std::to_string(static_cast<int>(heading) % 360), white,
		          1.f);

		// what the game is about, as on the map
		auto icon = [&](const SheetRect &r, const Vector3 &place, IntVector3 color) {
			constexpr float Size = 12.f;
			const float seen = towards(place, x);
			if (seen > 0.f)
				gfx.Image(x - Size * .5f, CompassTop + (CompassHeight - Size) * .5f, Size, Size, r.x, r.y,
				          r.w, r.h, ToColor(Lighter(color), seen));
		};
		World &world = viewer.world;
		auto mode = world.GetMode();
		if (mode && mode->ModeType() == IGameMode::m_CTF) {
			CTFGameMode &ctf = static_cast<CTFGameMode &>(*mode);
			for (int i = 0; i < 2; i++) {
				icon(BaseRect, ctf.GetTeam(i).basePos, world.GetTeam(i).color);
				if (!ctf.GetTeam(1 - i).hasIntel)
					icon(IntelRect, ctf.GetTeam(i).flagPos, world.GetTeam(i).color);
			}
		} else if (mode) {
			TCGameMode &tc = static_cast<TCGameMode &>(*mode);
			for (int i = 0; i < tc.GetNumTerritories(); i++) {
				const TCGameMode::Territory &t = tc.GetTerritory(i);
				icon(BaseRect, t.pos, t.ownerTeamId >= 2 ? white : world.GetTeam(t.ownerTeamId).color);
			}
		}

		// The waves of a new one would run over the edge of the bar.
		constexpr float Settled = 1.f;
		for (const Teamplay::Ping &ping : state.GetPings()) {
			const float seen =
			  (ping.surfaces & Teamplay::SurfaceCompass) ? towards(ping.position, x) : 0.f;
			if (seen > 0.f)
				DrawDiamond(gfx, x, CompassTop + CompassHeight * .5f, 5.f, ping.color,
				            seen * ping.GetOpacity(), Settled);
		}
		for (const Teamplay::Mark &mark : state.GetMarks()) {
			Player *const player =
			  (mark.surfaces & Teamplay::SurfaceCompass) ? FindMarked(viewer, mark) : nullptr;
			const float seen = player ? towards(player->GetPosition(), x) : 0.f;
			if (seen <= 0.f)
				continue;
			gfx.Rect(x, CompassTop + 1.f, 3.f, CompassHeight - 1.f, ToColor(IntVector3(0, 0, 0), .8f * seen));
			gfx.Rect(x, CompassTop, 2.f, CompassHeight - 1.f,
			         ToColor(GetColor(viewer, *player, mark), seen));
		}
	}

	void TeamMarks::Draw(Gfx &gfx, const Viewer &viewer) const {
		World &world = viewer.world;
		if (viewer.showTeam && state.CanShowTeam() && viewer.nameTags != Settings::NamesOff)
			for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
				auto player = world.GetPlayer(static_cast<unsigned int>(i));
				if (!player || !player->IsAlive() || !IsInTeam(viewer, *player))
					continue;
				const Teamplay::Mark *const mark = state.FindMark(player->GetId());
				if (!mark || !(mark->surfaces & Teamplay::SurfaceWorld))
					DrawArrow(gfx, viewer, *player, Lighter(world.GetTeam(player->GetTeamId()).color),
					          false, nullptr, true);
			}
		for (const Teamplay::Mark &mark : state.GetMarks()) {
			if (!(mark.surfaces & Teamplay::SurfaceWorld))
				continue;
			if (Player *const player = FindMarked(viewer, mark))
				DrawArrow(gfx, viewer, *player, GetColor(viewer, *player, mark), true, &mark.reason,
				          (mark.flags & Teamplay::MarkFlagShowName) != 0);
		}
		for (const Teamplay::Ping &ping : state.GetPings())
			if (ping.surfaces & Teamplay::SurfaceWorld)
				DrawPing(gfx, viewer, ping);
		if (viewer.showTeam && state.CanShowCompass())
			DrawCompass(gfx, viewer);

		const Teamplay::Mark *const own =
		  viewer.player ? state.FindMark(viewer.player->GetId()) : nullptr;
		if (own) {
			// so that they know that others can see them
			gfx.SetSqueeze(viewer.wide ? WideSqueeze : 1.f, MiddleX);
			std::string text = Tr("YOU ARE MARKED");
			if (!own->reason.empty())
				text += " - " + PlainText(own->reason);
			DrawLabel(gfx, MiddleX, 76.f, FitText(text, 400.f), Lighter(own->color), 1.f);
		}
	}

	void TeamMarks::AddTo(std::vector<MapMark> &marks, const Viewer &viewer) const {
		for (const Teamplay::Ping &ping : state.GetPings())
			if (ping.surfaces & Teamplay::SurfaceMinimap)
				marks.push_back({ping.position, ping.color, ping.GetOpacity(), ping.age});
		for (const Teamplay::Mark &mark : state.GetMarks()) {
			Player *const player =
			  (mark.surfaces & Teamplay::SurfaceMinimap) ? FindMarked(viewer, mark) : nullptr;
			if (player)
				marks.push_back({player->GetPosition(), GetColor(viewer, *player, mark), 1.f, -1.f});
		}
	}
} // namespace ps2
