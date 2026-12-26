// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include <Client/NetClient.h>
#include <Core/ServerAddress.h>

#include "damage_numbers.h"
#include "game.h"
#include "keyboard.h"
#include "messages.h"
#include "net_events.h"
#include "online_screens.h"
#include "pie_menu.h"
#include "team_marks.h"

namespace ps2 {
	/** A match on a server, which decides what happens. */
	class OnlineGame : public Game, public spades::client::Client {
	public:
		/** @param redraw shows a new picture while a map is unpacked. */
		OnlineGame(const spades::ServerAddress &address, const std::string &serverName,
		           Settings &settings, const Assets &assets, Audio &audio,
		           std::function<void()> redraw);
		~OnlineGame() override;

		std::string GetEndReason() const override { return endReason; }
		const spades::client::Teamplay &GetTeamplay() const { return marks.state; }
		bool IsNight() const override { return isNight; }

	protected:
		// Game
		void StepWorld(float dt) override;
		bool HasToWait() const override { return net->IsAwaitingSky() && worldAge < LongestWait; }
		void UpdateWithoutWorld(float dt, const MenuInput::Buttons &) override;
		void DrawWithoutWorld(Gfx &) override;
		bool UpdateScreens(float dt, const MenuInput::Buttons &) override;
		void DrawScreens(Gfx &) override;
		void DrawInWorld(Gfx &, const Camera &, const Atmosphere &) override;
		void AddMapMarks(std::vector<MapMark> &) override;
		void TakeInput(float dt, PadState &, uint32_t &pressed, bool busy) override;
		void HandleMenu(Menu::Action) override;
		void HandleWaiting(uint32_t pressed) override;
		void SelectPressed() override;
		void InputChanged() override;
		void ToolSelected() override { net->SendTool(); }
		void ColorSelected() override { net->SendHeldBlockColor(); }
		void ReloadStarted() override { net->SendReload(); }
		void FlashlightPressed() override;

		// IWorldListener
		void PlayerThrewGrenade(spades::client::Player &,
		                        stmp::optional<const spades::client::Grenade &>) override;
		void PlayerKilledPlayer(spades::client::Player &killer, spades::client::Player &victim,
		                        KillType) override;
		void BulletHitPlayer(spades::client::Player &hurt, HitType, spades::Vector3 hitPos,
		                     spades::client::Player &by,
		                     std::unique_ptr<spades::client::IBulletHitScanState> &) override;
		void LocalPlayerBlockAction(spades::IntVector3, BlockActionType) override;
		void LocalPlayerCreatedLineBlock(spades::IntVector3, spades::IntVector3) override;

		// Client
		stmp::optional<spades::client::World &> GetWorld() override;
		void SetWorld(spades::client::World *) override;
		void JoinedGame() override;
		void LocalPlayerCreated() override;
		void PlayerCreatedBlock(spades::client::Player &) override;
		void PlayerDestroyedBlockWithWeaponOrTool(spades::IntVector3) override;
		void PlayerDiggedBlock(spades::IntVector3) override;
		void GrenadeDestroyedBlock(spades::IntVector3) override;
		void PlayerSentChatMessage(spades::client::Player &, bool global,
		                           const std::string &) override;
		void ServerSentMessage(const std::string &) override;
		void PlayerDamaged(spades::client::Player &, int amount) override;
		void PlayerSwitchedFlashlight(spades::client::Player &, bool on, bool now) override;
		void FlashlightChanged(int playerId, const spades::client::FlashlightBeam &) override;
		void PieMenuReceived(spades::client::PieMenu menu) override { serverPies = std::move(menu); }
		void TeamplayConfigured(uint8_t features, float northX, float northY) override;
		void PingReceived(spades::client::Teamplay::Ping) override;
		void MarkReceived(spades::client::Teamplay::Mark) override;
		void NightChanged(bool night) override { isNight = night; }
		void PlayerCapturedIntel(spades::client::Player &) override;
		void PlayerPickedIntel(spades::client::Player &) override;
		void PlayerDropIntel(spades::client::Player &) override;
		void TeamCapturedTerritory(int teamId, int territoryId) override;
		void TeamWon(int teamId) override;
		void PlayerJoinedTeam(spades::client::Player &) override;
		void PlayerSpawned(spades::client::Player &) override;
		void PlayerLeaving(spades::client::Player &) override;

	private:
		std::string serverName, endReason;
		std::unique_ptr<spades::client::NetClient> net;
		/** How much of the map is unpacked, or negative. */
		float unpacked = -1.f;
		double lastRedraw = 0.;
		float time = 0.f;

		Messages messages;
		DamageNumbers damageNumbers;
		TeamMarks marks;
		TeamScreen teamScreen;
		ChatLogScreen chatLog;
		Keyboard keyboard;
		bool scoresOpen = false;

		PieMenuView pieMenu;
		/** What the server offers instead of our own, and it may offer nothing. */
		stmp::optional<spades::client::PieMenu> serverPies;
		/** Where the player looked when the menu was opened, and at whom, or -1. */
		spades::client::PieAim pieAim;
		int pieTarget = -1;
		bool pieSpectating = false;
		/** R3 is held, but the right stick still turns the view. */
		bool wantsPie = false;
		/** The player was aiming with a gun, and still is. */
		bool pieZoomed = false;
		/** These were for the menu. They have to be let go before they are for the player. */
		uint32_t takenButtons = 0;
		bool stickTaken = false;

		/** Seconds until the player can ask for a team again. */
		float joinWait = 0.f;
		int chosenTeam;
		/** The others have been told about the PS2. */
		bool greeted = false;

		/** Time that the world has not used yet. */
		float leftOver = 0.f;
		/** Seconds since there is a world. Everything at once would be loud. */
		float worldAge = 0.f;
		/** The world does not wait longer for a server that promised to say if it is night. */
		static constexpr float LongestWait = 3.f;
		bool isNight = false;
		float sinceSentPosition = 0.f;
		spades::Vector3 sentFront;
		int lastHealth = 0, lastKills = 0;
		/** The gun that the server knows, and seconds until it hears about another. */
		int sentGun = 0;
		float gunWait = 0.f;
		int aimCounter = 0;

		/** Handles what the server sent. Returns false if that was the end. */
		bool Receive();
		void End(const std::string &reason);
		void Join();
		void OpenChat(bool global);
		void OpenPieMenu();
		void SendSlice(const spades::client::PieSlice &slice);
		TeamMarks::Viewer GetViewer(const Camera &cam);
		/** Tells everybody, and if `important`, in the middle as well. */
		void Announce(const std::string &chat, const std::string &center);
		std::string NameOf(spades::client::Player &);
		std::string TeamNameOf(int team);
		void AnnounceIntel(spades::client::Player &, const char *what);
		void FindAimedAt();
	};
} // namespace ps2
