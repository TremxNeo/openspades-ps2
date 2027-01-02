// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#include "online_screens.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <Client/CTFGameMode.h>
#include <Client/IGameMode.h>
#include <Client/Player.h>
#include <Client/TCGameMode.h>

#include "button_icons.h"
#include "language.h"

using spades::client::CTFGameMode;
using spades::client::IGameMode;
using spades::client::TCGameMode;
using spades::client::World;

namespace ps2 {
	using namespace colors;

	namespace {
		constexpr float RowHeight = 22.f, SmallRowHeight = 17.f;

		/** Teams can have dark colours, which would be hard to read. */
		uint32_t TeamColor(World &world, int team, uint32_t alpha = 128) {
			if (team >= 2)
				return (White & 0xffffffU) | (alpha << 24);
			const spades::IntVector3 c = world.GetTeam(team).color;
			auto part = [](int v) { return static_cast<uint32_t>(v * 80 / 255 + 48); };
			return RGBA(part(c.x), part(c.y), part(c.z), alpha);
		}

		std::string TeamName(World &world, int team) {
			return team >= 2 ? std::string(Tr("Spectators"))
			                 : FitText(PlainText(world.GetTeam(team).name), 150.f);
		}

		int CountPlayers(World &world, int team) {
			int n = 0;
			for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
				auto p = world.GetPlayer(static_cast<unsigned int>(i));
				n += p && std::min(p->GetTeamId(), 2) == team;
			}
			return n;
		}

		/** What the teams have done, and how much of it is needed. */
		std::string TeamScore(World &world, int team) {
			auto mode = world.GetMode();
			if (!mode)
				return "";
			if (mode->ModeType() == IGameMode::m_CTF) {
				CTFGameMode &ctf = static_cast<CTFGameMode &>(*mode);
				return std::to_string(ctf.GetTeam(team).score) + " / " +
				       std::to_string(ctf.GetCaptureLimit());
			}
			TCGameMode &tc = static_cast<TCGameMode &>(*mode);
			int n = 0;
			for (int i = 0; i < tc.GetNumTerritories(); i++)
				n += tc.GetTerritory(i).ownerTeamId == team;
			return std::to_string(n) + " / " + std::to_string(tc.GetNumTerritories());
		}
	} // namespace

	TeamScreen::Result TeamScreen::Update(const MenuInput::Buttons &buttons, Settings &settings) {
		if (buttons.repeated & ButtonUp)
			team = (team + NumTeams - 1) % NumTeams;
		if (buttons.repeated & ButtonDown)
			team = (team + 1) % NumTeams;
		if (buttons.pressed & (ButtonLeft | ButtonRight))
			settings.ChooseGun((buttons.pressed & ButtonRight) ? 1 : -1);
		if (buttons.pressed & ButtonCross)
			return Result::Chosen;
		if ((buttons.pressed & (ButtonCircle | ButtonStart)) && cancellable)
			return Result::Cancelled;
		return Result::None;
	}

	void TeamScreen::Draw(Gfx &gfx, World &world, const Settings &settings) const {
		constexpr float W = 360.f, H = 197.f;
		const float x = (ViewW - W) * 0.5f, center = ViewW * 0.5f;
		float y = (ViewH - H) * 0.5f;
		gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
		gfx.Rect(x, y, W, H, Panel);
		y += 12.f;
		DrawText(gfx, x + 16.f, y, Tr("Choose a team"), White);
		y += RowHeight + 6.f;
		for (int i = 0; i < NumTeams; i++) {
			if (i == team)
				gfx.Rect(x + 8.f, y - 2.f, W - 16.f, RowHeight - 1.f, Selected);
			DrawText(gfx, x + 20.f, y, TeamName(world, i).c_str(), TeamColor(world, i));
			const int n = CountPlayers(world, i);
			const std::string text = Say(n == 1 ? "{0} player" : "{0} players", std::to_string(n));
			DrawTextRight(gfx, x + W - 20.f, y, text.c_str(), i == team ? White : Grey);
			y += RowHeight;
		}
		y += 12.f;
		const bool armed = team < 2;
		DrawText(gfx, x + 20.f, y, Tr("Gun"), armed ? White : Grey);
		for (int i = 0; i < Settings::NumGuns; i++) {
			const float gunX = x + 70.f + i * 90.f;
			if (armed && i == settings.nextGun)
				gfx.Rect(gunX, y - 2.f, 84.f, RowHeight - 1.f, Selected);
			DrawTextCentered(gfx, gunX + 42.f, y, Tr(Settings::GunNames[i]),
			                 !armed                  ? Grey
			                 : i == settings.nextGun ? Yellow
			                                         : White);
		}
		y += RowHeight + 14.f;
		const float width =
		  DrawText(gfx, x + 16.f, y, Tr(ICON_DPAD_UP_DOWN " team   " ICON_DPAD_LEFT_RIGHT " gun"),
		           Grey);
		DrawText(gfx, x + 28.f + width, y,
		         Tr(cancellable ? ICON_CROSS " go   " ICON_CIRCLE " back" : ICON_CROSS " go"),
		         Grey);
	}

	namespace {
		constexpr float LogLeft = 24.f, LogTop = 20.f, LogW = ViewW - 48.f, LogH = ViewH - 40.f;
		constexpr float LogHead = 40.f, LogFoot = 34.f;
		constexpr int LogRows =
		  static_cast<int>((LogH - LogHead - LogFoot) / Messages::LineHeight);
	} // namespace

	void ChatLogScreen::Update(const MenuInput::Buttons &buttons, const Messages &messages) {
		const int newest = messages.GetLogEnd();
		int at = end < 0 ? newest : end;
		if (buttons.repeated & ButtonUp)
			at--;
		if (buttons.repeated & ButtonDown)
			at++;
		// one line of the page before stays, to find the place again
		if (buttons.pressed & ButtonL1)
			at -= LogRows - 1;
		if (buttons.pressed & ButtonR1)
			at += LogRows - 1;
		at = std::max(at, messages.GetLogBegin() + LogRows);
		end = at >= newest ? -1 : at;
	}

	void ChatLogScreen::Draw(Gfx &gfx, const Messages &messages, bool wide) const {
		const float right = LogLeft + LogW, bottom = LogTop + LogH, top = LogTop + LogHead;
		gfx.SetSqueeze(wide ? WideSqueeze : 1.f, ViewW * 0.5f);
		gfx.Rect(LogLeft, LogTop, LogW, LogH, Panel);
		DrawText(gfx, LogLeft + 14.f, LogTop + 11.f, Tr("Chat log"), White);
		gfx.Rect(LogLeft + 10.f, LogTop + 34.f, LogW - 20.f, 1.f, Grey);

		const int newest = messages.GetLogEnd(), oldest = messages.GetLogBegin();
		const int last = end < 0 ? newest : end;
		const int first = std::max(last - LogRows, oldest);
		messages.DrawLog(gfx, LogLeft + 14.f, top, first, last);
		if (newest - oldest > LogRows) {
			// where this is among everything
			constexpr float Track = LogRows * Messages::LineHeight;
			const float scale = Track / (newest - oldest);
			gfx.Rect(right - 14.f, top, 4.f, Track, Selected);
			gfx.Rect(right - 14.f, top + (first - oldest) * scale, 4.f, (last - first) * scale, Grey);
		}
		gfx.Rect(LogLeft + 10.f, bottom - 27.f, LogW - 20.f, 1.f, Grey);
		DrawText(gfx, LogLeft + 14.f, bottom - 22.f,
		         Tr(ICON_DPAD_UP_DOWN " scroll   " ICON_L1 ICON_R1 " a page   " ICON_SQUARE
		                             " answer   " ICON_CIRCLE " back"),
		         Grey);
	}

	void DrawScores(Gfx &gfx, World &world, const Messages &messages, int ping, bool wide) {
		constexpr float Left = 24.f, Top = 20.f, W = ViewW - 48.f, H = ViewH - 40.f;
		constexpr float Half = W * 0.5f;
		constexpr int ChatLines = 3;
		const float bottom = Top + H;
		gfx.SetSqueeze(wide ? WideSqueeze : 1.f, ViewW * 0.5f);
		gfx.Rect(Left, Top, W, H, Panel);

		struct Row {
			int id, score;
		};
		const int own = world.GetLocalPlayer() ? world.GetLocalPlayer()->GetId() : -1;
		std::string spectators;
		std::vector<Row> rows[2];
		for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
			const int id = static_cast<int>(i);
			auto p = world.GetPlayer(static_cast<unsigned int>(id));
			if (!p)
				continue;
			if (p->GetTeamId() < 2)
				rows[p->GetTeamId()].push_back({id, world.GetPlayerPersistent(id).kills});
			else
				spectators += (spectators.empty() ? "" : ", ") + PlainText(p->GetName());
		}

		constexpr std::size_t MostRows = 16;
		const float listTop = Top + 36.f, listBottom = listTop + MostRows * SmallRowHeight;
		for (int team = 0; team < 2; team++) {
			const float x = Left + team * Half + 14.f, right = Left + (team + 1) * Half - 14.f;
			gfx.Rect(x - 6.f, Top + 8.f, Half - 16.f, 24.f, TeamColor(world, team, 40));
			std::vector<Row> &list = rows[team];
			std::string name = TeamName(world, team);
			if (list.size() > MostRows)
				name += " (" + std::to_string(list.size()) + ")";
			DrawText(gfx, x, Top + 11.f, name.c_str(), TeamColor(world, team));
			DrawTextRight(gfx, right, Top + 11.f, TeamScore(world, team).c_str(), White);

			std::stable_sort(list.begin(), list.end(),
			                 [](const Row &a, const Row &b) { return a.score > b.score; });
			// one's own line always shows
			for (std::size_t i = MostRows; i < list.size(); i++)
				if (list[i].id == own)
					std::swap(list[i], list[MostRows - 1]);
			float y = listTop;
			for (std::size_t i = 0; i < list.size() && i < MostRows; i++) {
				auto p = world.GetPlayer(static_cast<unsigned int>(list[i].id));
				const uint32_t color = list[i].id == own ? Yellow : p->IsAlive() ? White : Grey;
				const std::string number = "#" + std::to_string(list[i].id);
				DrawText(gfx, x, y, number.c_str(), Grey);
				DrawText(gfx, x + 40.f, y, FitText(PlainText(p->GetName()), 166.f).c_str(), color);
				DrawTextRight(gfx, right, y, std::to_string(list[i].score).c_str(), color);
				y += SmallRowHeight;
			}
		}

		if (!spectators.empty())
			DrawText(gfx, Left + 14.f, listBottom,
			         FitText(Say("Watching: {0}", spectators), W - 180.f).c_str(), Grey);
		messages.DrawHistory(gfx, Left + 14.f, bottom - 28.f, ChatLines);
		if (messages.GetLogEnd() > 0)
			DrawTextRight(gfx, Left + W - 14.f, listBottom, Tr(ICON_DPAD_UP " chat log"), Grey);
		gfx.Rect(Left + 10.f, bottom - 27.f, W - 20.f, 1.f, Grey);
		DrawText(gfx, Left + 14.f, bottom - 22.f,
		         Tr(ICON_SQUARE " talk to all   " ICON_TRIANGLE " to your team   " ICON_CIRCLE
		                        " close"),
		         Grey);
		char text[24];
		std::snprintf(text, sizeof(text), "Ping %d", ping);
		DrawTextRight(gfx, Left + W - 14.f, bottom - 22.f, text, White);
	}
} // namespace ps2
