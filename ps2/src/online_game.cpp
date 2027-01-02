// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// `Sources/Client/Client_NetHandler.cpp`, and what `Client_Update.cpp` sends.

#include "online_game.h"

#include <algorithm>
#include <cmath>
#include <new>

#include <Client/CTFGameMode.h>
#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>
#include <Client/Grenade.h>
#include <Client/Player.h>
#include <Client/TCGameMode.h>
#include <Client/Weapon.h>
#include <Core/Exception.h>

#include "button_icons.h"
#include "key_names.h"
#include "language.h"
#include "map_loader.h"
#include "platform.h"

using spades::IntVector3;
using spades::MakeVector3;
using spades::Vector3;
using spades::client::GameMap;
using spades::client::Grenade;
using spades::client::NetClient;
using spades::client::Player;
using spades::client::TCGameMode;
using spades::client::Teamplay;
using spades::client::World;

namespace ps2 {
	namespace {
		const char *const Phrases[] = {
		  "Hello!",       "Good game!",    "Thank you!",       "Nice shot!",
		  "Sorry!",       "Yes",           "No",               "Follow me!",
		  "Help me!",     "Enemies here!", "Defend our base!", "I have the intel!",
		  "Lag, sorry",   "I play this on a PS2",
		};
		constexpr int NumPhrases = sizeof(Phrases) / sizeof(Phrases[0]);
		/** Servers cut off longer messages. */
		constexpr std::size_t MaxChat = 90;

		int IndexOf(WeaponType gun) {
			return static_cast<int>(std::find(Settings::Guns, Settings::Guns + Settings::NumGuns, gun) -
			                        Settings::Guns);
		}
	} // namespace

	OnlineGame::OnlineGame(const spades::ServerAddress &address, const std::string &serverName,
	                       Settings &settings, const Assets &assets, Audio &audio,
	                       std::function<void()> redraw)
	    : Game(Menu::Context::Online, settings, assets, audio), serverName(serverName),
	      chosenTeam(0), sentFront(MakeVector3(0, 0, 0)) {
		this->redraw = std::move(redraw);
		onMapProgress = [this](float done) {
			unpacked = done;
			net->KeepAlive();
			if (GetSeconds() - lastRedraw > 0.1) {
				this->redraw();
				lastRedraw = GetSeconds();
			}
		};
		net.reset(new NetClient(this));
		net->Connect(address);
	}

	OnlineGame::~OnlineGame() {
		net.reset();
		onMapProgress = nullptr;
		audio.SetMuted(false);
	}

	void OnlineGame::End(const std::string &reason) {
		if (!endReason.empty())
			return;
		// what the server says may follow
		const std::string lost = "Disconnected: ";
		endReason = reason.empty() ? Tr("The connection has ended.")
		            : reason.compare(0, lost.size(), lost) == 0
		              ? Say("Disconnected: {0}", Tr(reason.substr(lost.size())))
		              : Tr(reason);
		request = Request::Leave;
		ReplaceWorld(nullptr);
	}

	bool OnlineGame::Receive() {
		if (!endReason.empty())
			return false;
		try {
			net->DoEvents(0);
			if (net->GetStatus() == spades::client::NetClientStatusNotConnected)
				End(net->GetStatusString());
		} catch (const spades::Exception &e) {
			End(e.GetShortMessage());
		} catch (const std::bad_alloc &) {
			End("There is not enough memory for this map.");
		} catch (const std::exception &e) {
			End(e.what());
		}
		return endReason.empty();
	}

#pragma mark - Before the match

	void OnlineGame::UpdateWithoutWorld(float dt, const MenuInput::Buttons &buttons) {
		time += dt;
		unpacked = -1.f;
		pieMenu.Close();
		if (Receive() && (buttons.pressed & ButtonCircle))
			request = Request::Leave;
	}

	void OnlineGame::DrawWithoutWorld(Gfx &gfx) {
		using namespace colors;
		gfx.Rect(0, 0, ViewW + 1, ViewH + 1, RGBA(12, 14, 18));
		const float center = ViewW * 0.5f;
		gfx.SetSqueeze(settings.IsWide() ? WideSqueeze : 1.f, center);
		DrawTextCentered(gfx, center, 150.f, FitText(PlainText(serverName), 480.f).c_str(), White);

		const bool receiving = net->GetStatus() == spades::client::NetClientStatusReceivingMap;
		std::string status = PlainText(Tr(net->GetStatusString()));
		float done = 0.f;
		if (!endReason.empty()) {
			status = Tr("Leaving the server");
		} else if (unpacked >= 0.f) {
			status = Tr("Unpacking the map");
			done = unpacked;
		} else if (receiving) {
			done = net->GetMapReceivingProgress();
		} else if (net->GetStatus() == spades::client::NetClientStatusConnected) {
			status = Tr("Preparing the map");
			done = 1.f;
		}
		DrawTextCentered(gfx, center, 184.f, FitText(status, 480.f).c_str(), Grey);
		constexpr float BarWidth = 280.f;
		gfx.Rect(center - BarWidth * 0.5f, 214.f, BarWidth, 8.f, RGBA(40, 44, 52));
		if (receiving || done > 0.f) {
			gfx.Rect(center - BarWidth * 0.5f, 214.f, BarWidth * std::min(done, 1.f), 8.f, White);
		} else {
			// something that moves, as long as nobody knows how long it takes
			const float at = 0.5f - 0.5f * cosf(time * 2.f);
			gfx.Rect(center - BarWidth * 0.5f + (BarWidth - 40.f) * at, 214.f, 40.f, 8.f, Grey);
		}
		if (endReason.empty())
			DrawTextCentered(gfx, center, 244.f, Tr(ICON_CIRCLE " cancel"), Grey);
	}

	stmp::optional<World &> OnlineGame::GetWorld() {
		if (world)
			return *world;
		return {};
	}

	void OnlineGame::SetWorld(World *newWorld) {
		std::unique_ptr<World> owned(newWorld);
		ReplaceWorld(std::move(owned));
		messages.Clear();
		damageNumbers.Clear();
		marks.state.ClearPlaces();
		teamScreen.Close();
		keyboard.Close();
		scoresOpen = false;
		joinWait = 0.f;
		leftOver = worldAge = 0.f;
		hudState.aimedAt.clear();
		hudState.watched.clear();
		if (net && net->ServerSwitchesFlashlights())
			SwitchFlashlight(false, false);
		audio.SetMuted(newWorld != nullptr);
	}

	void OnlineGame::JoinedGame() {
		// the colours of the teams and the fog have just arrived
		redraw();
		PrepareWorld();
		for (int i = 0; i < 2; i++)
			messages.SetTeamColor(i, world->GetTeam(i).color);
		hudState.hint = ICON_SELECT " scores and chat   " ICON_START " menu";
		hudState.online = true;
		freePosition = MakeVector3(256, 256, 4);
		freeVelocity = MakeVector3(0, 0, 0);
		yaw = 0.f;
		pitch = 1.5f;
		teamScreen.Open(chosenTeam, false);
	}

	void OnlineGame::Join() {
		const int team = teamScreen.GetTeam();
		chosenTeam = team;
		const WeaponType gun = team == 2 ? RIFLE_WEAPON : Settings::Guns[settings.nextGun];
		Player *const player = GetLocalPlayer();
		if (!player) {
			if (joinWait <= 0.f)
				net->SendJoin(team == 2 ? 255 : team, gun, settings.name, lastKills);
			joinWait = 5.f;
			return;
		}
		if (player->GetTeamId() != team && !(team == 2 && player->IsSpectator()))
			net->SendTeamChange(team == 2 ? 255 : team);
		if (team != 2 && player->GetWeaponType() != gun)
			net->SendWeaponChange(gun);
		sentGun = settings.nextGun;
		teamScreen.Close();
	}

	void OnlineGame::LocalPlayerCreated() {
		Player &player = GetPlayer();
		teamScreen.Close();
		joinWait = 0.f;
		chosenTeam = std::min(player.GetTeamId(), 2);
		lastHealth = player.GetHealth();
		PlayerAppeared();
		if (player.IsSpectator()) {
			// somewhere above the middle
			int ground = 0;
			while (ground < 62 && !world->GetMap()->IsSolid(256, 256, ground))
				ground++;
			freePosition = MakeVector3(256, 256, ground - 12.f);
			pitch = 0.3f;
		} else {
			settings.gun = sentGun = IndexOf(player.GetWeaponType());
		}
		if (!greeted && settings.joinMessage)
			net->SendChat(Settings::JoinMessage, true);
		greeted = true;
	}

#pragma mark - During the match

	bool OnlineGame::UpdateScreens(float dt, const MenuInput::Buttons &buttons) {
		if (keyboard.IsOpen()) {
			if (keyboard.Update(dt, buttons) == Keyboard::Result::Done &&
			    !keyboard.GetText().empty())
				net->SendChat(keyboard.GetText(), keyboard.GetOption() == 0);
			return true;
		}
		if (teamScreen.IsOpen()) {
			switch (teamScreen.Update(buttons, settings)) {
				case TeamScreen::Result::Chosen: Join(); break;
				case TeamScreen::Result::Cancelled: teamScreen.Close(); break;
				default:
					// there is nothing to go back to
					if (!GetLocalPlayer() && (buttons.pressed & ButtonStart)) {
						teamScreen.Close();
						menu.SetOpen(true);
					}
			}
			return true;
		}
		if (scoresOpen) {
			if (buttons.pressed & (ButtonSquare | ButtonTriangle))
				OpenChat((buttons.pressed & ButtonSquare) != 0);
			else if (chatLog.IsOpen() && (buttons.pressed & ButtonCircle))
				chatLog.Close();
			else if (chatLog.IsOpen() && !(buttons.pressed & (ButtonSelect | ButtonStart)))
				chatLog.Update(buttons, messages);
			else if (buttons.pressed & ButtonUp)
				chatLog.Open();
			else if (buttons.pressed & (ButtonSelect | ButtonCircle | ButtonStart | ButtonCross))
				scoresOpen = false;
			return true;
		}
		if (!GetLocalPlayer() && !menu.IsOpen())
			teamScreen.Open(chosenTeam, false);
		return teamScreen.IsOpen();
	}

	void OnlineGame::OpenChat(bool global) {
		keyboard.Open(Tr("Say something"), "", MaxChat, {Tr("To everybody"), Tr("To your team")},
		              global ? 0 : 1, Phrases, NumPhrases);
	}

	/** `Client::OpenPieMenu` of ZeroSpades. */
	void OnlineGame::OpenPieMenu() {
		using spades::client::PieContext;
		// not every server lets players put marks on places
		const spades::client::PieMenu &menu =
		  serverPies ? *serverPies : spades::client::BuiltInPieMenu(marks.state.CanSendPing());
		if (menu.pies.empty()) {
			ShowNotice(Tr("This server does not offer a quick menu."), Hud::AlertType::Notice);
			return;
		}

		// what the camera looks at is what the words are about
		Player &player = *GetLocalPlayer();
		pieAim = spades::client::PieAim();
		pieAim.origin = MakeVector3(shownFrom.x, shownFrom.y, shownFrom.z);
		pieAim.direction = MakeVector3(shownFrom.cosYaw * shownFrom.cosPitch,
		                               shownFrom.sinYaw * shownFrom.cosPitch, shownFrom.sinPitch);
		const GameMap::RayCastResult ray = world->GetMap()->CastRay2(
		  pieAim.origin, pieAim.direction, GameMap::DefaultWidth + GameMap::DefaultHeight);
		auto distance = [&](const Vector3 &p) { return (p - pieAim.origin).GetLength(); };
		if (ray.hit && !ray.startSolid) {
			pieAim.block = ray.hitBlock;
			pieAim.point = ray.hitPos;
		}
		pieTarget = -1;
		const World::WeaponRayCastResult shot =
		  world->WeaponRayCast(pieAim.origin, pieAim.direction, player.GetId());
		if (shot.hit && shot.playerId &&
		    (!pieAim.point || distance(shot.hitPos) < distance(*pieAim.point))) {
			pieAim.point = shot.hitPos;
			pieTarget = static_cast<int>(*shot.playerId);
		}

		PieContext context = pieAim.block ? spades::client::PieContextBlock
		                                  : spades::client::PieContextSky;
		pieSpectating = player.IsSpectator();
		if (pieSpectating)
			context = spades::client::PieContextSpectator;
		else if (!player.IsAlive())
			context = spades::client::PieContextDead;
		else if (pieTarget >= 0)
			context = world->GetPlayer(pieTarget)->GetTeamId() == player.GetTeamId()
			            ? spades::client::PieContextTeammate
			            : spades::client::PieContextEnemy;
		std::vector<spades::client::Pie> pies = menu.PiesFor(context);
		if (!pies.empty())
			pieMenu.Open(std::move(pies), context);
	}

	void OnlineGame::SendSlice(const spades::client::PieSlice &slice) {
		// In our own menu, these words ask for a ping. As a packet it cannot be mistaken for chat.
		const std::string command = "/pingmark %h ";
		if (!serverPies && slice.text.compare(0, command.size(), command) == 0) {
			if (pieAim.point && marks.state.CanSendPing() && IsAlive())
				net->SendPing(*pieAim.point, slice.text.substr(command.size()));
			return;
		}
		net->SendChat(ExpandPieText(slice.text, pieTarget, pieAim), slice.global);
	}

	void OnlineGame::TakeInput(float dt, PadState &pad, uint32_t &pressed, bool busy) {
		// Whoever turns the view quickly may press the stick by accident, so the menu waits
		// until the stick is back in the middle.
		const bool tilted = pad.rx * pad.rx + pad.ry * pad.ry > .3f * .3f;
		Player *const player = GetLocalPlayer();
		takenButtons &= pad.buttons;
		stickTaken = stickTaken && tilted;
		wantsPie = (wantsPie || (pressed & ButtonR3)) && (pad.buttons & ButtonR3);
		if (busy || !player || player->IsSpectator() != pieSpectating)
			pieMenu.Close();

		const bool wasOpen = pieMenu.IsOpen();
		if (wasOpen) {
			if (const spades::client::PieSlice *const slice = pieMenu.Update(dt, pad, pressed))
				SendSlice(*slice);
		} else if (wantsPie && !tilted && !busy && player && !(pad.buttons & ButtonDown)) {
			wantsPie = false;
			OpenPieMenu();
			pieZoomed = IsAlive() && player->IsToolWeapon();
		}
		if (wasOpen || pieMenu.IsOpen()) {
			// a gun may stay at the eye, but nothing else goes on
			pieZoomed = pieZoomed && (pad.buttons & ButtonL2);
			takenButtons |= pad.buttons & (ButtonL1 | ButtonR1 | ButtonR2 | ButtonCross |
			                               ButtonCircle | ButtonR3 | (pieZoomed ? 0 : ButtonL2));
			stickTaken = true;
		}
		pad.buttons &= ~takenButtons;
		pressed &= ~takenButtons;
		if (stickTaken)
			pad.rx = pad.ry = 0.f;
		hudState.middleCovered = pieMenu.IsOpen();
	}

	void OnlineGame::HandleMenu(Menu::Action action) {
		switch (action) {
			case Menu::Action::TeamAndGun:
				teamScreen.Open(chosenTeam, GetLocalPlayer() != nullptr);
				break;
			case Menu::Action::ButtonList: hudState.showHelp = true; break;
			case Menu::Action::Leave: request = Request::Leave; break;
			case Menu::Action::EditName: request = Request::EditName; break;
			case Menu::Action::Save: request = Request::SaveSettings; break;
			default: break;
		}
	}

	void OnlineGame::HandleWaiting(uint32_t pressed) {
		if (IsPlaying() && (pressed & (ButtonLeft | ButtonRight))) {
			settings.ChooseGun((pressed & ButtonRight) ? 1 : -1);
			// they may go on to the one after it
			gunWait = 0.6f;
		}
		if (pressed & (ButtonL1 | ButtonR1))
			WatchNext((pressed & ButtonR1) ? 1 : -1);
		if (pressed & ButtonTriangle)
			WatchNobody();
	}

	void OnlineGame::InputChanged() {
		Player &player = GetPlayer();
		net->SendPlayerInput(player.GetInput());
		net->SendWeaponInput(player.GetWeaponInput());
		const Vector3 front = player.GetFront();
		if (front.x != sentFront.x || front.y != sentFront.y || front.z != sentFront.z) {
			sentFront = front;
			net->SendOrientation(front);
		}
	}

	void OnlineGame::StepWorld(float dt) {
		if (!Receive() || !IsReady())
			return;
		time += dt;
		worldAge += dt;
		if (worldAge > 0.1f)
			audio.SetMuted(false);
		joinWait = std::max(joinWait - dt, 0.f);
		gunWait = std::max(gunWait - dt, 0.f);
		messages.Update(dt);
		hudState.chatShown = messages.IsChatShown();
		damageNumbers.Update(dt);
		marks.Update(dt);
		hudState.compass = settings.teamMarkers && marks.state.CanShowCompass();
		hudState.hitMarker = std::max(hudState.hitMarker - dt * 4.f, 0.f);

		// The same steps as on the server, or players would not be where it thinks they
		// are. The clock is not exact enough to say how often the TV has shown a picture.
		constexpr float Step = 1.f / 60.f;
		const float steps = dt / Step, whole = floorf(steps + 0.5f);
		leftOver += whole >= 1.f && fabsf(steps - whole) < 0.1f ? whole * Step : dt;
		for (; leftOver >= Step * 0.999f; leftOver -= Step)
			world->Advance(Step);

		Player *const player = GetLocalPlayer();
		if (!player)
			return;
		lastKills = world->GetPlayerPersistent(player->GetId()).kills;
		if (player->IsSpectator()) {
			Player *const watched = GetWatchedPlayer();
			hudState.watched = watched ? Say("Watching {0}", NameOf(*watched))
			                           : Tr(ICON_L1 ICON_R1 " watch a player   " ICON_START
			                                                " join a team");
			return;
		}
		Player *const watched = GetWatchedPlayer();
		hudState.watched = watched && watched != player ? Say("Watching {0}", NameOf(*watched)) : "";
		if (player->GetHealth() < lastHealth)
			audio.PlayLocal(static_cast<SoundId>(static_cast<int>(SoundId::FleshLocal1) +
			                                     spades::SampleRandomInt(0, 3)));
		lastHealth = player->GetHealth();
		FindAimedAt();

		if (player->IsAlive()) {
			sinceSentPosition += dt;
			if (sinceSentPosition > 1.f) {
				net->SendPosition();
				sinceSentPosition = 0.f;
			}
		} else {
			hudState.respawnTime = std::max(player->GetRespawnTime() - world->GetTime(), 0.f);
			if (gunWait <= 0.f && settings.nextGun != sentGun) {
				sentGun = settings.nextGun;
				net->SendWeaponChange(Settings::Guns[sentGun]);
			}
		}
	}

	/** `Client::HotTrackedPlayer`: only of one's own team. */
	void OnlineGame::FindAimedAt() {
		if (++aimCounter % 4)
			return;
		hudState.aimedAt.clear();
		if (!IsAlive() || settings.nameTags != Settings::NamesOn)
			return;
		Player &player = GetPlayer();
		const World::WeaponRayCastResult hit =
		  world->WeaponRayCast(player.GetEye(), player.GetFront(), player.GetId());
		if (!hit.hit || !hit.playerId)
			return;
		Player &other = world->GetPlayer(hit.playerId.value()).value();
		if (other.GetTeamId() != player.GetTeamId())
			return;
		const int distance =
		  static_cast<int>((other.GetEye() - player.GetEye()).GetLength() + .5f);
		hudState.aimedAt = NameOf(other) + " [" + std::to_string(distance) +
		                   (distance == 1 ? " block]" : " blocks]");
	}

	TeamMarks::Viewer OnlineGame::GetViewer(const Camera &cam) {
		Player *const local = GetLocalPlayer(), *const watched = GetWatchedPlayer();
		return {*world,
		        local,
		        cam,
		        watched ? watched->GetPosition() : MakeVector3(cam.x, cam.y, cam.z),
		        settings.teamMarkers,
		        settings.nameTags,
		        IsAlive() ? viewWeapon->GetAimDownState() : 0.f,
		        settings.IsWide()};
	}

	void OnlineGame::DrawInWorld(Gfx &gfx, const Camera &cam, const Atmosphere &atmosphere) {
		marks.DrawBodies(gfx, GetViewer(cam), bodies, atmosphere);
	}

	void OnlineGame::AddMapMarks(std::vector<MapMark> &list) {
		marks.AddTo(list, GetViewer(shownFrom));
	}

	void OnlineGame::DrawScreens(Gfx &gfx) {
		const bool wide = settings.IsWide();
		if (scoresOpen && chatLog.IsOpen()) {
			chatLog.Draw(gfx, messages, wide);
		} else if (scoresOpen) {
			DrawScores(gfx, *world, messages, net->GetPing(), wide);
		} else if (IsHudHidden()) {
			pieMenu.Draw(gfx, wide);
		} else if (!mapScreen.IsOpen()) {
			marks.Draw(gfx, GetViewer(shownFrom));
			if (settings.damageNumbers && IsPlaying())
				damageNumbers.Draw(gfx, shownFrom, wide);
			messages.Draw(gfx, wide, hud->BelowMinimap());
			pieMenu.Draw(gfx, wide);
		}
		if (teamScreen.IsOpen())
			teamScreen.Draw(gfx, *world, settings);
		if (keyboard.IsOpen())
			keyboard.Draw(gfx, wide);
	}

#pragma mark - What the local player does

	void OnlineGame::PlayerThrewGrenade(Player &p, stmp::optional<const Grenade &> grenade) {
		Game::PlayerThrewGrenade(p, grenade);
		if (IsLocal(p) && grenade)
			net->SendGrenade(*grenade);
	}

	void OnlineGame::LocalPlayerBlockAction(IntVector3 pos, BlockActionType type) {
		net->SendBlockAction(pos, type);
	}

	void OnlineGame::LocalPlayerCreatedLineBlock(IntVector3 from, IntVector3 to) {
		net->SendBlockLine(from, to);
	}

	void OnlineGame::BulletHitPlayer(Player &hurt, HitType type, Vector3 hitPos, Player &by,
	                                 std::unique_ptr<spades::client::IBulletHitScanState> &state) {
		/** Each pellet of a shotgun comes here, but they are heard once. */
		struct Heard : spades::client::IBulletHitScanState {
			bool hit = false, head = false;
		};
		if (IsLocal(hurt))
			return; // heard once the server says so
		effects->Blood(hitPos);
		if (!state)
			state.reset(new Heard());
		Heard &heard = static_cast<Heard &>(*state);
		if (!heard.hit) {
			SoundParam loud;
			loud.volume = 4.f;
			if (type == HitTypeMelee)
				audio.Play(SoundId::SpadeHitPlayer, hitPos);
			else
				PlayRandom(SoundId::Flesh1, 3, hitPos, loud);
			heard.hit = true;
		}
		if (!IsLocal(by))
			return;
		net->SendHit(hurt.GetId(), type);
		if (type != HitTypeMelee && !net->ServerReportsDamage())
			damageNumbers.Add(hurt.GetId(), by.GetWeapon().GetDamage(type, 0.f), hitPos);
		if (type == HitTypeHead && !heard.head) {
			SoundParam soft;
			soft.volume = 0.5f;
			audio.PlayMessage(SoundId::HeadshotFeedback, soft);
			heard.head = true;
		}
		hudState.hitMarker = 1.f;
		hudState.hitFriend = hurt.GetTeamId() == by.GetTeamId();
	}

#pragma mark - What the server says

	std::string OnlineGame::NameOf(Player &p) { return PlainText(p.GetName()); }

	std::string OnlineGame::TeamNameOf(int team) {
		return team >= 2 ? std::string(Tr("Spectator")) : PlainText(world->GetTeam(team).name);
	}

	void OnlineGame::PlayerCreatedBlock(Player &p) {
		audio.Play(SoundId::Build, p.GetEye() + p.GetFront());
	}

	void OnlineGame::PlayerDestroyedBlockWithWeaponOrTool(IntVector3 b) {
		if (!world->GetMap()->IsSolid(b.x, b.y, b.z))
			return;
		audio.Play(SoundId::BlockDestroy, MakeVector3(b) + .5f);
		Fragments(b);
	}

	void OnlineGame::PlayerDiggedBlock(IntVector3 b) {
		audio.Play(SoundId::BlockDestroy, MakeVector3(b) + .5f);
		for (int z = -1; z <= 1; z++)
			Fragments(IntVector3::Make(b.x, b.y, b.z + z));
	}

	void OnlineGame::GrenadeDestroyedBlock(IntVector3 b) { BlastFragments(b); }

	void OnlineGame::Announce(const std::string &chat, const std::string &center) {
		messages.AddChat(chat);
		if (!center.empty())
			messages.AddCenter(center);
	}

	void OnlineGame::PlayerSentChatMessage(Player &p, bool global, const std::string &text) {
		messages.AddChat((global ? "[Global] " : "") +
		                 Messages::TeamColored(p.GetName(), p.GetTeamId()) + ": " + text);
		if (!IsLocal(p))
			audio.PlayMessage(SoundId::Chat);
	}

	void OnlineGame::SelectPressed() {
		scoresOpen = true;
		chatLog.Close();
	}

	void OnlineGame::ServerSentMessage(const std::string &said) {
		Player *const player = GetLocalPlayer();
		const std::string text = WithButtons(said, player && player->GetTool() == Player::ToolBlock);
		const std::string kind = text.substr(0, 3), rest = text.size() > 3 ? text.substr(3) : "";
		if (kind == "N% ")
			ShowNotice(PlainText(rest), Hud::AlertType::Notice);
		else if (kind == "!% ")
			ShowNotice(PlainText(rest), Hud::AlertType::Error);
		else if (kind == "%% ")
			ShowNotice(PlainText(rest), Hud::AlertType::Warning);
		else if (kind == "C% ")
			messages.AddCenter(rest);
		else
			messages.AddChat(text);
	}

	void OnlineGame::PlayerDamaged(Player &p, int amount) {
		if (!IsLocal(p))
			damageNumbers.Add(p.GetId(), amount, p.GetEye());
	}

	void OnlineGame::FlashlightPressed() {
		if (net->ServerSwitchesFlashlights())
			net->SendFlashlight(!HasFlashlight()); // it answers
		else
			Game::FlashlightPressed();
	}

	void OnlineGame::PlayerSwitchedFlashlight(Player &p, bool on, bool now) {
		flashlights.Switch(p.GetId(), on);
		if (IsLocal(p))
			SwitchFlashlight(on, now);
	}

	void OnlineGame::FlashlightChanged(int playerId, const spades::client::FlashlightBeam &beam) {
		flashlights.SetBeam(playerId, beam);
	}

	void OnlineGame::TeamplayConfigured(uint8_t features, float northX, float northY) {
		marks.state.ApplyConfig(features, northX, northY);
	}

	void OnlineGame::PingReceived(Teamplay::Ping ping) {
		if (!ping.left.Removes() && world) {
			// one that is not in the world has no place there for a name
			const unsigned int id = static_cast<unsigned int>(ping.playerId);
			auto player = id < world->GetNumPlayerSlots() ? world->GetPlayer(id)
			                                              : stmp::optional<Player &>();
			if (player && ping.surfaces && !(ping.surfaces & Teamplay::SurfaceWorld))
				messages.AddChat(Messages::TeamColored(player->GetName(), player->GetTeamId()) +
				                 (ping.reason.empty() ? "" : ": " + ping.reason));
			audio.PlayMessage(SoundId::Ping);
		}
		marks.state.SetPing(std::move(ping));
	}

	void OnlineGame::MarkReceived(Teamplay::Mark mark) { marks.state.SetMark(std::move(mark)); }

	void OnlineGame::PlayerSpawned(Player &p) {
		marks.state.PlayerSpawned(p.GetId());
		// A new life starts without the light, whether or not the last one ended, and the server
		// does not say so.
		if (net->ServerSwitchesFlashlights())
			PlayerSwitchedFlashlight(p, false, false);
	}

	void OnlineGame::AnnounceIntel(Player &p, const char *what) {
		const int other = 1 - p.GetTeamId();
		Announce(Say(what, Messages::TeamColored(p.GetName(), p.GetTeamId()),
		             Messages::TeamColored(TeamNameOf(other), other)),
		         Say(what, NameOf(p), TeamNameOf(other)));
	}

	void OnlineGame::PlayerCapturedIntel(Player &p) {
		AnnounceIntel(p, "{0} captured {1}'s intel");
		if (Player *const local = GetLocalPlayer())
			audio.PlayMessage(p.GetTeamId() == local->GetTeamId() ? SoundId::YourTeamCaptured
			                                                    : SoundId::EnemyCaptured);
	}

	void OnlineGame::PlayerPickedIntel(Player &p) {
		AnnounceIntel(p, "{0} picked up {1}'s intel");
		audio.PlayMessage(SoundId::IntelPickedUp);
	}

	void OnlineGame::PlayerDropIntel(Player &p) {
		AnnounceIntel(p, "{0} dropped {1}'s intel");
	}

	void OnlineGame::TeamCapturedTerritory(int team, int territory) {
		const int old =
		  static_cast<TCGameMode &>(*world->GetMode()).GetTerritory(territory).ownerTeamId;
		const std::string name = TeamNameOf(team);
		if (old < 2)
			Announce(Say("{0} captured {1}'s territory", Messages::TeamColored(name, team),
			             Messages::TeamColored(TeamNameOf(old), old)),
			         Say("{0} captured {1}'s territory", name, TeamNameOf(old)));
		else
			Announce(Say("{0} captured a neutral territory", Messages::TeamColored(name, team)),
			         Say("{0} captured a neutral territory", name));
		if (Player *const local = GetLocalPlayer())
			audio.PlayMessage(team == local->GetTeamId() ? SoundId::YourTeamCaptured
			                                           : SoundId::EnemyCaptured);
	}

	void OnlineGame::TeamWon(int team) {
		Announce(Say("{0} wins!", Messages::TeamColored(TeamNameOf(team), team)),
		         Say("{0} wins!", TeamNameOf(team)));
		if (Player *const local = GetLocalPlayer())
			audio.PlayMessage(team == local->GetTeamId() ? SoundId::Win : SoundId::Lose);
	}

	void OnlineGame::PlayerJoinedTeam(Player &p) {
		messages.AddChat(Say("{0} joined {1} team", p.GetName(),
		                     Messages::TeamColored(TeamNameOf(p.GetTeamId()), p.GetTeamId())));
	}

	void OnlineGame::PlayerLeaving(Player &p) {
		if (IsWatching(p)) {
			WatchNext(1);
			if (IsWatching(p))
				WatchNobody();
		}
		flashlights.Forget(p.GetId());
		marks.state.PlayerLeft(p.GetId());
		corpses.Remove(p.GetId());
		// somebody else may get this number
		if (pieTarget == p.GetId())
			pieMenu.Close();
		messages.AddChat(
		  Say("Player {0} has left", Messages::TeamColored(p.GetName(), p.GetTeamId())));
	}

	void OnlineGame::PlayerKilledPlayer(Player &killer, Player &victim, KillType type) {
		Game::PlayerKilledPlayer(killer, victim, type);
		if (net->ServerSwitchesFlashlights())
			PlayerSwitchedFlashlight(victim, false, false);
		if (IsLocal(victim)) {
			keyboard.Close();
			hudState.aimedAt.clear();
		}

		std::string cause;
		switch (type) {
			case KillTypeWeapon: cause = Settings::GunNames[IndexOf(killer.GetWeaponType())]; break;
			case KillTypeHeadshot: cause = "Headshot"; break;
			case KillTypeMelee: cause = "Melee"; break;
			case KillTypeGrenade: cause = "Grenade"; break;
			case KillTypeFall: cause = "Fall"; break;
			case KillTypeTeamChange: cause = "Team change"; break;
			case KillTypeClassChange: cause = "Weapon change"; break;
			default: cause = "?"; break;
		}
		cause = Tr(cause);
		const bool alone = &killer == &victim;
		if (!alone && killer.GetTeamId() == victim.GetTeamId())
			cause = Messages::Colored(cause, Messages::Red);
		else if (IsLocal(killer) || IsLocal(victim))
			cause = Messages::Colored(cause, Messages::Grey);
		std::string line =
		  Messages::TeamColored(killer.GetName(), killer.GetTeamId()) + " [" + cause + "]";
		if (!alone)
			line += " " + Messages::TeamColored(victim.GetName(), victim.GetTeamId());
		messages.AddKill(line);

		if (!alone && IsLocal(killer))
			messages.AddCenter(Say("You have killed {0}", NameOf(victim)));
		else if (!alone && IsLocal(victim))
			messages.AddCenter(Say("You were killed by {0}", NameOf(killer)));
	}
} // namespace ps2
