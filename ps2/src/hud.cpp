// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <Client/CTFGameMode.h>
#include <Client/IGameMode.h>
#include <Client/TCGameMode.h>
#include <Client/Weapon.h>

#include "assets.h"
#include "button_icons.h"
#include "controls_screen.h"
#include "language.h"
#include "ui.h"

using spades::IntVector3;
using spades::MakeVector3;
using spades::Mix;
using spades::Vector3;
using spades::client::CTFGameMode;
using spades::client::IGameMode;
using spades::client::Player;
using spades::client::TCGameMode;
using spades::client::Weapon;
using spades::client::World;

namespace ps2 {
	namespace {
		// TVs may cut off the edge of the picture
		constexpr float MarginX = 28.f, MarginY = 22.f;
		constexpr float Right = ViewW - MarginX, Bottom = ViewH - MarginY;
		constexpr float LineHeight = TextHeight - 3;
		/** `cg_hudHotbarY` */
		constexpr float ItemsTop = ViewH * .64f;

		/** A colour that pictures are multiplied by. */
		uint32_t Tint(float r, float g, float b, float a = 1.f) {
			auto part = [](float v) {
				return static_cast<uint32_t>(std::max(0.f, std::min(v, 1.f)) * 128.f);
			};
			return RGBA(part(r), part(g), part(b), part(a));
		}
		const uint32_t White = 0x80808080U;

		void DrawImage(Gfx &gfx, const SheetRect &r, float x, float y, float w, float h,
		               uint32_t color) {
			gfx.Image(x, y, w, h, r.x, r.y, r.w, r.h, color);
		}

		/** `x` is the left end, or the right end if `alignRight`. */
		void DrawNumber(Gfx &gfx, float x, float y, int number, bool alignRight,
		                uint32_t color) {
			char text[12];
			std::snprintf(text, sizeof(text), "%d", std::max(number, 0));
			if (alignRight)
				for (const char *c = text; *c; c++)
					x -= NumberGlyphs[*c - '0'].advance;
			for (const char *c = text; *c; c++) {
				const GlyphRect &g = NumberGlyphs[*c - '0'];
				// the picture has 5 pixels around the digit for its shadow
				gfx.Image(x - 5.f, y - 5.f, g.w, g.h, g.x, g.y, g.w, g.h, color);
				x += g.advance;
			}
		}
		constexpr float DigitHeight = NumberHeight - 10;

		/** `client::MapView`'s softened team colours. */
		uint32_t MapColor(IntVector3 v, float opacity) {
			const Vector3 c = MakeVector3(v) / 255.f;
			const float average = (c.x + c.y + c.z) * (1.f / 3.f);
			return Tint(Mix(c.x, average, 0.5f) * .8f + .2f, Mix(c.y, average, 0.5f) * .8f + .2f,
			            Mix(c.z, average, 0.5f) * .8f + .2f, opacity);
		}
	} // namespace

	Hud::Hud(const SurfaceMap &surface) : surface(surface) {
		std::fill(minimap, minimap + MinimapSize * MinimapSize, 0);
	}

	void Hud::Clear() {
		hurtItems.clear();
		hurtTime = damageTime = itemsUntil = -10.f;
		health = 100;
		item = -1;
	}

	void Hud::Update(float dt, Settings::SmallMap smallMap) {
		time += dt;
		// as fast as `MapView::Update`
		const float step = dt * 10.f;
		const auto approach = [&](float &value, float target) {
			value = value < target ? std::min(value + step, target) : std::max(value - step, target);
		};
		if (smallMap != Settings::SmallMap::Off) {
			const float scale = smallMap == Settings::SmallMap::Near ? 1.f : 2.f;
			if (minimapShown > 0.f)
				approach(minimapScale, scale);
			else
				minimapScale = scale;
		}
		approach(minimapShown, smallMap == Settings::SmallMap::Off ? 0.f : 1.f);
		for (std::size_t i = 0; i < hurtItems.size();) {
			hurtItems[i].fade -= dt;
			if (hurtItems[i].fade < 0.f)
				hurtItems.erase(hurtItems.begin() + i);
			else
				i++;
		}
	}

	void Hud::ShowAlert(const std::string &text, AlertType type, float seconds) {
		// repeating the same notice must not make its border flash again
		if (text != alert || type != alertType || time > alertDisappearTime)
			alertAppearTime = time;
		alert = text;
		alertType = type;
		alertDisappearTime = time + seconds;
	}

	void Hud::HideAlert(const std::string &text) {
		if (text == alert)
			alertDisappearTime = std::min(alertDisappearTime, time);
	}

	void Hud::AddHurt(Vector3 direction) {
		hurtTime = time;
		direction.z = 0.f;
		if (direction.GetLength() < 0.01f)
			return;
		if (hurtItems.size() >= 6)
			hurtItems.erase(hurtItems.begin());
		hurtItems.push_back({direction.Normalize(), 3.f});
	}

	IntVector3 Hud::PaletteColor(int index) {
		static const int hues[8][3] = {{128, 128, 128}, {256, 0, 0},   {256, 128, 0},
		                               {256, 256, 0},   {0, 256, 0},   {0, 256, 256},
		                               {0, 0, 256},     {256, 0, 256}};
		const int *hue = hues[index / 8];
		const int shade = index % 8;
		int c[3];
		for (int i = 0; i < 3; i++) {
			if (shade < 4)
				c[i] = hue[i] * (shade * 2 + 1) / 8 - 1;
			else
				c[i] = hue[i] + (256 - hue[i]) * ((shade - 4) * 2 + 1) / 8 - 1;
			c[i] = std::max(c[i], 0);
		}
		return IntVector3::Make(c[0], c[1], c[2]);
	}

	float Hud::BelowMinimap() const { return MarginY + (MinimapSize + 6.f) * minimapShown; }

	void Hud::Draw(Gfx &gfx, World &world, Player *player, const MapViewpoint &viewpoint,
	               const State &state) {
		// a wide picture keeps everything the same distance from its edge
		const float squeeze = state.wide ? WideSqueeze : 1.f;
		auto alignLeft = [&] { gfx.SetSqueeze(squeeze, 0.f); };
		auto alignRight = [&] { gfx.SetSqueeze(squeeze, ViewW); };
		auto alignCenter = [&] { gfx.SetSqueeze(squeeze, ViewW * 0.5f); };

		if (state.hidden) {
			alignCenter();
			// long enough to read it, and gone before the video gets interesting
			if (state.hiddenTime < 2.5f && !state.showHelp)
				DrawTextCentered(gfx, ViewW * 0.5f, ViewH * 0.7f,
				                 Tr(ICON_SELECT " + " ICON_SQUARE " shows the display again"),
				                 White);
			DrawMessages(gfx, state);
			return;
		}
		if (player && player->IsAlive())
			DrawAlive(gfx, *player, state);
		else if (player)
			DrawDead(gfx, state);
		if (minimapShown > 0.f) {
			alignRight();
			DrawMinimap(gfx, world, viewpoint);
		}

		alignLeft();
		if (player)
			DrawHealth(gfx, player->GetHealth());

		char text[32];
		if (state.showSpeed) {
			std::snprintf(text, sizeof(text), "%d FPS", state.framesPerSecond);
			DrawText(gfx, MarginX, MarginY, text, Tint(1.f, 1.f, 1.f, .8f));
		}
		if (time < 10.f && !state.showHelp)
			DrawText(gfx, MarginX, MarginY + LineHeight, Tr(state.hint), White);

		alignCenter();
		if (!state.watched.empty())
			DrawTextCentered(gfx, ViewW * 0.5f, MarginY + (state.compass ? 36.f : 0.f),
			                 state.watched.c_str(), White);
		DrawAlert(gfx, state);
		DrawMessages(gfx, state);
	}

	void Hud::DrawMessages(Gfx &gfx, const State &state) {
		if (!state.padConnected)
			DrawTextCentered(gfx, ViewW * 0.5f, ViewH * 0.3f, Tr("Plug a controller into port 1"),
			                 Tint(1.f, 1.f, .3f));
		if (state.showHelp)
			DrawHelp(gfx, state);
	}

	void Hud::DrawAlive(Gfx &gfx, Player &player, const State &state) {
		const float squeeze = state.wide ? WideSqueeze : 1.f;
		gfx.SetSqueeze(1.f, 0.f);
		DrawHurtFlash(gfx, player);
		gfx.SetSqueeze(squeeze, ViewW * 0.5f);
		DrawHurtRing(gfx, player);

		// the weapon's own sights take over while aiming
		const float sight = player.IsToolWeapon() ? 1.f - state.aimDownState * 1.6f : 1.f;
		if (sight > 0.f && !state.middleCovered)
			DrawImage(gfx, SightRect, (ViewW - SightRect.w) * 0.5f, (ViewH - SightRect.h) * 0.5f,
			          SightRect.w, SightRect.h, Tint(1.f, 1.f, 1.f, sight));
		if (state.hitMarker > 0.f)
			DrawHitMarker(gfx, state);
		if (!state.aimedAt.empty() && !state.middleCovered)
			DrawTextCentered(gfx, ViewW * 0.5f, ViewH * 0.5f + 18.f, state.aimedAt.c_str(), White);

		gfx.SetSqueeze(squeeze, ViewW);
		const char *const message = DrawAmmo(gfx, player);
		if (player.GetTool() == Player::ToolBlock)
			DrawPalette(gfx, state.paletteIndex, state.choosingColor);
		gfx.SetSqueeze(squeeze, ViewW * 0.5f);
		if (state.middleCovered)
			return;
		DrawItems(gfx, player, state);
		if (message)
			DrawTextCentered(gfx, ViewW * 0.5f, ItemsTop + 26.f, Tr(message), White);
	}

	void Hud::DrawHealth(Gfx &gfx, int newHealth) {
		if (newHealth < health) {
			damageTime = time;
			damage = health - newHealth;
		} else if (newHealth > health) {
			damageTime = -10.f;
		}
		health = newHealth;

		constexpr float BarWidth = 48.f, BarHeight = 5.f;
		const float since = time - damageTime, part = std::min(health / 100.f, 1.f);
		// the number runs down, and what is gone stays on the bar for a moment
		const float recent = std::max(1.f - since / .25f, 0.f);
		const float lost = std::max(0.f, std::min(1.f - (since - .4f) / .3f, 1.f));
		const float less = 1.f - .7f * (1.f - part);
		DrawNumber(gfx, MarginX, Bottom - DigitHeight - BarHeight - 5.f,
		           health + static_cast<int>(damage * recent), false, Tint(1.f, less, less));

		const float left = MarginX, top = Bottom - BarHeight, width = floorf(BarWidth * part);
		gfx.Rect(left - 1.f, top - 1.f, BarWidth + 2.f, BarHeight + 2.f, RGBA(0, 0, 0, 64));
		if (lost > 0.f) {
			const float more = std::min(ceilf(BarWidth * damage / 100.f), BarWidth - width);
			gfx.Rect(left + width, top, more, BarHeight,
			         RGBA(255, static_cast<uint32_t>(80.f + 175.f * recent),
			              static_cast<uint32_t>(80.f + 175.f * recent),
			              static_cast<uint32_t>(lost * 90.f)));
		}
		const uint32_t rest = static_cast<uint32_t>(255.f * (less + (1.f - less) * recent));
		gfx.Rect(left, top, width, BarHeight, RGBA(255, rest, rest));
	}

	void Hud::DrawItems(Gfx &gfx, Player &player, const State &state) {
		if (player.GetTool() != item) {
			itemTime = item < 0 ? -10.f : time;
			item = player.GetTool();
		}
		// a little longer than ZeroSpades: without number keys, one goes through all of them
		constexpr float Longer = .5f, FadeTime = .2f;
		if (state.showItems)
			itemsUntil = time + Longer;
		const float shown = std::min((itemsUntil - time) / FadeTime, 1.f);
		if (shown <= 0.f)
			return;

		const SheetRect *const gun = player.GetWeaponType() == SMG_WEAPON       ? &SmgIconRect
		                             : player.GetWeaponType() == SHOTGUN_WEAPON ? &ShotgunIconRect
		                                                                        : &RifleIconRect;
		const SheetRect *const icons[4] = {&SpadeIconRect, &BlockIconRect, gun, &GrenadeIconRect};
		constexpr float Height = 20.f, Spacing = 12.f;
		float x = Spacing;
		for (int i = 0; i < 4; i++)
			if (player.IsToolSelectable(static_cast<Player::ToolType>(i)))
				x -= icons[i]->w + Spacing;
		x = floorf(ViewW * 0.5f + x * 0.5f);
		for (int i = 0; i < 4; i++) {
			if (!player.IsToolSelectable(static_cast<Player::ToolType>(i)))
				continue;
			const SheetRect &icon = *icons[i];
			float y = ItemsTop + (Height - icon.h) * 0.5f, opacity = shown;
			if (i == item)
				y -= floorf(Height * .5f * std::min((time - itemTime) * 10.f, 1.f));
			else
				opacity *= .35f;
			DrawImage(gfx, icon, x + 1.f, y + 1.f, icon.w, icon.h, Tint(0.f, 0.f, 0.f, opacity));
			DrawImage(gfx, icon, x, y, icon.w, icon.h, Tint(1.f, 1.f, 1.f, opacity));
			x += icon.w + Spacing;
		}
	}

	/** `HitFeedback.png` is a cross without its middle. */
	void Hud::DrawHitMarker(Gfx &gfx, const State &state) {
		const uint32_t color = state.hitFriend ? Tint(.02f, 1.f, .02f, state.hitMarker)
		                                       : Tint(1.f, .02f, .04f, state.hitMarker);
		for (int i = 0; i < 4; i++) {
			const float dx = (i & 1) ? 1.f : -1.f, dy = (i & 2) ? 1.f : -1.f;
			for (int j = 0; j < 7; j++)
				gfx.Rect(ViewW * 0.5f + dx * (j + 6.f) - 1.f, ViewH * 0.5f + dy * (j + 6.f) - 1.f,
				         2.f, 2.f, color);
		}
	}

	void Hud::DrawDead(Gfx &gfx, const State &state) {
		// between the big messages and the body on the ground
		constexpr float DeadTop = 152.f;
		gfx.SetSqueeze(1.f, 0.f);
		gfx.Rect(0, 0, ViewW, ViewH, RGBA(80, 0, 0, 40));
		gfx.SetSqueeze(state.wide ? WideSqueeze : 1.f, ViewW * 0.5f);
		std::string text = Tr("You will be back soon.");
		if (state.respawnTime > 0.f)
			text = Say("You died. Back in {0}.",
			           std::to_string(static_cast<int>(state.respawnTime) + 1));
		DrawTextCentered(gfx, ViewW * 0.5f, DeadTop, text.c_str(), White);
		text = Say("Next gun: {0}", Tr(state.nextGun));
		DrawTextCentered(gfx, ViewW * 0.5f, DeadTop + 24.f, text.c_str(), Tint(1.f, 1.f, .5f));
		DrawTextCentered(gfx, ViewW * 0.5f, DeadTop + 42.f, Tr(ICON_DPAD_LEFT_RIGHT " change it"),
		                 Tint(.7f, .7f, .7f));
	}

	void Hud::DrawHurtFlash(Gfx &gfx, Player &player) {
		const float flash = (time - hurtTime) / .35f;
		if (flash >= 0.f && flash < 1.f) {
			const float strength =
			  std::min((1.f - flash) * (.3f + (1.f - player.GetHealth() / 100.f) * .7f), .9f);
			gfx.Rect(0, 0, ViewW, ViewH, RGBA(200, 0, 0, static_cast<uint32_t>(strength * 100.f)));
		}
	}

	void Hud::DrawHurtRing(Gfx &gfx, Player &player) {
		const Vector3 front = player.GetFront2D();
		for (const HurtItem &item : hurtItems) {
			const float fade = std::min(item.fade * 2.f, 1.f);
			const float c = -(item.direction.x * front.x + item.direction.y * front.y);
			const float s = -(item.direction.y * front.x - item.direction.x * front.y);
			// where the sheet's part of `HurtRing2.png` is on the desktop's 2x1 quad
			const float x0 = 144.f / 256.f - 1.f, x1 = 368.f / 256.f - 1.f;
			const float y0 = 1.f - 24.f / 256.f, y1 = 1.f - 84.f / 256.f;
			const float corners[4][2] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
			float xy[8];
			for (int i = 0; i < 4; i++) {
				const float x = corners[i][0], y = corners[i][1], size = ViewH * .3f;
				xy[i * 2] = ViewW * 0.5f + (x * c - y * s) * size;
				xy[i * 2 + 1] = ViewH * 0.5f + (x * s + y * c) * size;
			}
			gfx.ImageQuad(xy, HurtRingRect.x, HurtRingRect.y, HurtRingRect.w, HurtRingRect.h,
			              Tint(1.f, 1.f, 1.f, fade), true);
		}
	}

	const char *Hud::DrawAmmo(Gfx &gfx, Player &player) {
		float iconHeight = 0.f;
		int stock = 0, warnLevel = 0;
		const char *message = nullptr;

		switch (player.GetTool()) {
			case Player::ToolSpade: stock = player.GetNumBlocks(); break;
			case Player::ToolBlock:
				stock = player.GetNumBlocks();
				if (stock == 0)
					message = "Out of Block";
				break;
			case Player::ToolGrenade:
				stock = player.GetNumGrenades();
				if (stock == 0)
					message = "Out of Grenade";
				break;
			case Player::ToolWeapon: {
				Weapon &weapon = player.GetWeapon();
				SheetRect icon = RifleBulletRect;
				float iconWidth = 6.f, spacing = 2.f;
				iconHeight = 24.f;
				if (weapon.GetWeaponType() == SMG_WEAPON) {
					icon = SmgBulletRect;
					iconWidth = 4.f;
					iconHeight = 16.f;
				} else if (weapon.GetWeaponType() == SHOTGUN_WEAPON) {
					icon = ShotgunBulletRect;
					iconWidth = 30.f;
					iconHeight = 7.5f;
					spacing = -6.f;
				}
				const int clip = weapon.GetAmmo();
				const int clipSize = std::max(weapon.GetClipSize(), clip);
				for (int i = 0; i < clipSize; i++)
					DrawImage(gfx, icon, Right - (i + 1) * (iconWidth + spacing),
					          Bottom - iconHeight, iconWidth, iconHeight,
					          clip >= i + 1 ? White : Tint(.4f, .4f, .4f));

				stock = weapon.GetStock();
				warnLevel = weapon.GetMaxStock() / 3;
				if (weapon.IsReloading() || player.IsAwaitingReloadCompletion())
					message = "Reloading";
				else if (clip == 0 && stock == 0)
					message = "Out of Ammo";
				else if (stock > 0 && clip < weapon.GetClipSize() / 4)
					message = "Press " ICON_SQUARE " to Reload";
				break;
			}
		}

		DrawNumber(gfx, Right, Bottom - iconHeight - DigitHeight - (iconHeight > 0.f ? 4.f : 0.f),
		           stock, true,
		           stock == 0           ? Tint(1.f, .3f, .3f)
		           : stock <= warnLevel ? Tint(1.f, 1.f, .3f)
		                                : White);
		return message;
	}

	void Hud::DrawPalette(Gfx &gfx, int selected, bool choosing) {
		const float left = Right - 84.f, top = Bottom - DigitHeight - 100.f;
		if (choosing) {
			gfx.Rect(left, top + 1.f, 86.f, 86.f, RGBA(128, 128, 128, 64));
			const char *const hint = Tr(ICON_RSTICK " choose");
			DrawText(gfx, Right - TextWidth(hint), top - LineHeight - 2.f, hint, White);
		}
		// `Palette.png`: the plain and the selected frame, each as fill and outline
		auto cell = [&](int i, float v) {
			const IntVector3 c = PaletteColor(i);
			const float x = left + 10.f * (i % 8), y = top + 10.f * (i / 8);
			const uint32_t fill = RGBA(c.x >> 1, c.y >> 1, c.z >> 1);
			gfx.Image(x, y, 16.f, 16.f, PaletteRect.x, PaletteRect.y + v, 16.f, 16.f, fill);
			gfx.Image(x, y, 16.f, 16.f, PaletteRect.x + 16.f, PaletteRect.y + v, 16.f, 16.f,
			          White);
		};
		for (int i = 0; i < 64; i++)
			if (i != selected)
				cell(i, 0.f);
		if (selected >= 0)
			cell(selected, 16.f);
	}

	bool Hud::ReadMinimap(int x0, int y0, int width, int height, int step) {
		const uint32_t *const cells = surface.Cells();
		uint32_t difference = 0;
		for (int y = y0; y < y0 + height * step; y += step) {
			const uint32_t *const row = cells + SurfaceMap::IndexY(y);
			uint16_t *const out = minimap + ((y / step) & (MinimapSize - 1)) * MinimapSize;
			const bool lineY = (y & 63) == 0;
			for (int x = x0; x < x0 + width * step; x += step) {
				uint32_t c = row[SurfaceMap::IndexX(x)];
				// the grid that map squares are named after
				if ((lineY && (x & (2 * step))) || ((x & 63) == 0 && (y & (2 * step))))
					c = (c >> 2) & 0x3f3f3f;
				c = ((c >> 3) & 0x1f) | ((c >> 6) & 0x3e0) | ((c >> 9) & 0x7c00) | 0x8000;
				uint16_t &texel = out[(x / step) & (MinimapSize - 1)];
				difference |= texel ^ c;
				texel = static_cast<uint16_t>(c);
			}
		}
		return difference != 0;
	}

	bool Hud::UpdateMinimap(int x0, int y0, int step) {
		// Every place of the map always has the same texel, so moving only needs the rows
		// and columns that are new.
		const int moveX = (x0 - minimapX) / step, moveY = (y0 - minimapY) / step;
		bool changed;
		if (step != minimapStep || abs(moveX) >= MinimapSize || abs(moveY) >= MinimapSize) {
			ReadMinimap(x0, y0, MinimapSize, MinimapSize, step);
			changed = true;
		} else {
			const int fromX = moveX > 0 ? x0 + (MinimapSize - moveX) * step : x0,
			          fromY = moveY > 0 ? y0 + (MinimapSize - moveY) * step : y0;
			changed = moveX || moveY;
			if (moveX)
				ReadMinimap(fromX, y0, abs(moveX), MinimapSize, step);
			if (moveY)
				ReadMinimap(x0, fromY, MinimapSize, abs(moveY), step);
			// dug or built blocks show half a second later
			constexpr int RowsAtOnce = 4;
			minimapRow = (minimapRow + RowsAtOnce) & (MinimapSize - 1);
			changed |= ReadMinimap(x0, y0 + minimapRow * step, MinimapSize, RowsAtOnce, step);
		}
		minimapX = x0;
		minimapY = y0;
		minimapStep = step;
		return changed;
	}

	void Hud::DrawMinimap(Gfx &gfx, World &world, const MapViewpoint &viewpoint) {
		const float left = Right - MinimapSize,
		            top = MarginY - (1.f - minimapShown) * (MarginY + MinimapSize + 2.f);
		const Vector3 position = viewpoint.position;
		// Between both sizes, it is a part of the picture for the larger one.
		const int step = minimapScale > 1.f ? 2 : 1, size = MinimapSize * step;
		// whole steps only, or the picture would flicker while it moves
		auto start = [&](float p) {
			const int first = static_cast<int>(floorf(p)) - size / 2;
			return std::max(0, std::min(first, 512 - size)) / step * step;
		};
		const int x0 = start(position.x), y0 = start(position.y);
		float shownX = static_cast<float>(x0), shownY = static_cast<float>(y0);
		const float shownSize = MinimapSize * minimapScale;
		if (minimapScale < step) {
			const auto part = [&](float p) {
				return std::max(0.f, std::min(p - shownSize * 0.5f, 512.f - shownSize));
			};
			shownX = part(position.x);
			shownY = part(position.y);
		}

		const bool changed = UpdateMinimap(x0, y0, step);
		gfx.Rect(left - 1.f, top - 1.f, MinimapSize + 2.f, MinimapSize + 2.f, RGBA(0, 0, 0, 96));
		gfx.Minimap(minimap, changed, shownX / step, shownY / step, shownSize / step, left, top);
		const float scale = 1.f / minimapScale;
		DrawMapIcons(gfx, world, viewpoint, shownX, shownY, left, top, scale, scale, MinimapSize,
		             MinimapSize);
		viewpoint.tracers->Draw(gfx, shownX, shownY, left, top, scale, scale, MinimapSize, MinimapSize);
	}

	/** `DrawPingDiamond` of ZeroSpades. */
	void DrawDiamond(Gfx &gfx, float x, float y, float size, IntVector3 color, float opacity,
	                 float age) {
		const Vector3 plain = MakeVector3(color) / 255.f, white = MakeVector3(1.f, 1.f, 1.f),
		              black = MakeVector3(0.f, 0.f, 0.f);
		x = floorf(x);
		y = floorf(y);
		auto fill = [&](float s, Vector3 c, float a) {
			const float xy[8] = {x, y - s, x + s, y, x - s, y, x, y + s};
			gfx.ImageQuad(xy, WhiteRect.x + 1.f, WhiteRect.y + 1.f, 2.f, 2.f,
			              Tint(c.x, c.y, c.z, a), false);
		};
		auto wave = [&](float since, float strength) {
			constexpr float Lasts = .75f, Grows = 1.6f;
			if (since < 0.f || since >= Lasts)
				return;
			const float left = 1.f - since / Lasts;
			const float s = size * (1.f + Grows * (1.f - left * left * left));
			const Vector3 c = Mix(plain, white, .45f);
			// a line from one corner to the next, with soft edges
			const float half = std::max(size * .15f * left, .5f) + .7f;
			for (int i = 0; i < 4; i++) {
				const float dx = i == 0 || i == 3 ? 1.f : -1.f, dy = i < 2 ? -1.f : 1.f;
				const float ax = x + dx * s, ay = y, bx = x, by = y + dy * s;
				const float nx = dx * half * .7071f, ny = dy * half * .7071f;
				const float xy[8] = {ax + nx, ay + ny, bx + nx, by + ny,
				                     ax - nx, ay - ny, bx - nx, by - ny};
				gfx.ImageQuad(xy, LineRect.x + 1.f, LineRect.y, LineRect.w - 2.f, LineRect.h,
				              Tint(c.x, c.y, c.z, left * left * strength * opacity), false);
			}
		};
		for (int i = 0; i < 3; i++)
			wave(age - i * .3f, 1.f);
		constexpr float Quiet = 1.8f, Period = 1.6f;
		if (age >= Quiet)
			wave(fmodf(age - Quiet, Period), .55f);

		// it comes a little too large, and then settles
		constexpr float Appears = .35f;
		if (age < Appears) {
			const float t = std::max(age, 0.f) / Appears - 1.f;
			size *= 1.f + 2.7f * t * t * t + 1.7f * t * t;
			opacity *= std::min(age / .08f, 1.f);
			if (size <= 0.f || opacity <= 0.f)
				return;
		}
		const float line = std::max(1.f, size * .14f) * 1.414f;
		fill(size + line, black, .85f * opacity);
		fill(size, Mix(plain, white, .45f), opacity);
		fill(size - line, plain, opacity);
		if (size * .3f >= 1.f)
			fill(size * .3f, Mix(plain, white, .75f), opacity);
	}

	/** `MapView::Draw` */
	void DrawMapIcons(Gfx &gfx, World &world, const MapViewpoint &viewpoint, float x0, float y0,
	                  float left, float top, float scaleX, float scaleY, float width,
	                  float height) {
		auto icon = [&](const SheetRect &r, Vector3 position, Vector3 front, float cx, float cy,
		                uint32_t color) {
			const float mx = (position.x - x0) * scaleX, my = (position.y - y0) * scaleY;
			if (mx < 0.f || my < 0.f || mx > width || my > height)
				return;
			// turn "up" towards where the player looks
			const float c = -front.y, s = front.x;
			float xy[8];
			for (int i = 0; i < 4; i++) {
				const float x = ((i & 1) ? r.w : 0) - cx, y = ((i & 2) ? r.h : 0) - cy;
				xy[i * 2] = floorf(left + mx) + x * c - y * s;
				xy[i * 2 + 1] = floorf(top + my) + x * s + y * c;
			}
			gfx.ImageQuad(xy, r.x, r.y, r.w, r.h, color, false);
		};
		auto upright = [&](const SheetRect &r, Vector3 position, IntVector3 color) {
			icon(r, position, MakeVector3(0, -1, 0), r.w * 0.5f, r.h * 0.5f, MapColor(color, 1.f));
		};

		icon(ViewRect, viewpoint.position, viewpoint.front, ViewRect.w * 0.5f, ViewRect.h,
		     MapColor(viewpoint.color, .9f));

		auto mode = world.GetMode();
		if (mode && mode->ModeType() == IGameMode::m_CTF) {
			CTFGameMode &ctf = static_cast<CTFGameMode &>(*mode);
			for (int i = 0; i < 2; i++) {
				const IntVector3 color = world.GetTeam(i).color;
				const CTFGameMode::Team &others = ctf.GetTeam(1 - i);
				upright(BaseRect, ctf.GetTeam(i).basePos, color);
				if (!others.hasIntel) {
					upright(IntelRect, ctf.GetTeam(i).flagPos, color);
				} else if (viewpoint.team == 1 - i && others.carrier < world.GetNumPlayerSlots()) {
					auto carrier = world.GetPlayer(others.carrier);
					if (carrier)
						upright(IntelRect, carrier->GetPosition(), color);
				}
			}
		} else if (mode) {
			TCGameMode &tc = static_cast<TCGameMode &>(*mode);
			for (int i = 0; i < tc.GetNumTerritories(); i++) {
				const TCGameMode::Territory &t = tc.GetTerritory(i);
				upright(BaseRect, t.pos,
				        t.ownerTeamId >= 2 ? IntVector3::Make(255, 255, 255)
				                           : world.GetTeam(t.ownerTeamId).color);
			}
		}

		for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
			auto p = world.GetPlayer(static_cast<unsigned int>(i));
			if (p && p->IsAlive() && !p->IsSpectator() &&
			    (viewpoint.team >= 2 || p->GetTeamId() == viewpoint.team))
				icon(PlayerRect, p->GetPosition(), p->GetFront2D(), PlayerRect.w * 0.5f,
				     PlayerRect.h * 0.5f, MapColor(p->GetColor(), 1.f));
		}

		for (const MapMark &mark : viewpoint.marks) {
			const float x = (mark.position.x - x0) * scaleX, y = (mark.position.y - y0) * scaleY;
			// waves would leave the window
			constexpr float Size = 5.f;
			if (x < Size || y < Size || x > width - Size || y > height - Size)
				continue;
			if (mark.age >= 0.f) {
				DrawDiamond(gfx, left + x, top + y, Size, mark.color, mark.opacity, mark.age);
			} else {
				const Vector3 c = MakeVector3(mark.color) / 255.f;
				const auto dot = [&](float size, uint32_t color) {
					gfx.Image(floorf(left + x) - size, floorf(top + y) - size, size * 2.f, size * 2.f,
					          BallRect.x, BallRect.y, BallRect.w, BallRect.h, color);
				};
				dot(8.f, Tint(0.f, 0.f, 0.f, mark.opacity));
				dot(6.f, Tint(c.x, c.y, c.z, mark.opacity));
			}
		}
	}

	void Hud::DrawAlert(Gfx &gfx, const State &state) {
		const float fade = std::min(1.f - (time - alertDisappearTime), 1.f);
		if (fade <= 0.f)
			return;
		const float borderFade =
		  std::max(std::min(1.f - (time - alertAppearTime) * 1.5f, 1.f), 0.f) * fade;

		const float margin = 6.f, textWidth = TextWidth(alert.c_str());
		const bool icon = alertType != AlertType::Notice;
		const float w = floorf(textWidth + margin * 2.f + (icon ? 22.f : 0.f));
		const float h = TextHeight + margin * 2.f - 2.f;
		const float x = floorf((ViewW - w) * 0.5f),
		            y = state.chatShown ? 150.f : floorf((ViewH - h) * 0.7f + 40.f);

		if (icon) {
			const uint32_t color = RGBA(255, alertType == AlertType::Warning ? 255 : 0, 0,
			                            static_cast<uint32_t>(borderFade * 90.f));
			gfx.Rect(x - 1.f, y - 1.f, w + 2.f, 1.f, color);
			gfx.Rect(x - 1.f, y + h, w + 2.f, 1.f, color);
			gfx.Rect(x - 1.f, y, 1.f, h, color);
			gfx.Rect(x + w, y, 1.f, h, color);
		}
		gfx.Rect(x, y, w, h, RGBA(0, 0, 0, static_cast<uint32_t>(fade * 64.f)));
		if (icon)
			DrawImage(gfx, AlertRect, x + margin, y + (h - 16.f) * 0.5f, 16.f, 16.f,
			          Tint(1.f, alertType == AlertType::Warning ? 1.f : 0.f, 0.f, fade));
		DrawText(gfx, x + w - margin - textWidth, y + margin - 1.f, alert.c_str(),
		         Tint(1.f, 1.f, 1.f, fade));
	}

	void Hud::DrawHelp(Gfx &gfx, const State &state) {
		DrawControls(gfx, state.wide, state.online);
		const auto tenths = [](float v) {
			const int whole = static_cast<int>(v * 10.f);
			return std::to_string(whole / 10) + "." + std::to_string(whole % 10);
		};
		const std::string lines[] = {
		  Say("Game {0} ms, graphics {1} ms", tenths(state.gameTime), tenths(state.drawTime)) +
		    ", " + std::to_string(state.samples) + "x",
		  Say("Map: {0} faces, {1} parts made per second", std::to_string(state.numFaces),
		      std::to_string(state.numMade)),
		  Say("Memory: {0} KB left", std::to_string(state.freeMemory))};
		for (int i = 0; i < 3; i++)
			DrawTextCentered(gfx, ViewW * .5f, ControlsEnd + i * 15.f, lines[i].c_str(), colors::Grey);
	}
} // namespace ps2
