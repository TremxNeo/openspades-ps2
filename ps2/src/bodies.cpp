// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// After `ClientPlayer::AddToSceneThirdPersonView` and the `ThirdPerson.as` skins in
// `Resources/Scripts/Skin`, as they are in ZeroSpades.

#include "bodies.h"

#include <algorithm>
#include <cmath>

#include <Client/CTFGameMode.h>
#include <Client/GameMap.h>
#include <Client/GameMapWrapper.h>
#include <Client/IGameMode.h>
#include <Client/Player.h>
#include <Client/TCGameMode.h>
#include <Client/Weapon.h>

#include "shadow.h"

using spades::IntVector3;
using spades::MakeVector3;
using spades::Matrix4;
using spades::Vector3;
using spades::client::CTFGameMode;
using spades::client::IGameMode;
using spades::client::Player;
using spades::client::PlayerInput;
using spades::client::TCGameMode;
using spades::client::World;

namespace ps2 {
	namespace {
		constexpr float Pi = static_cast<float>(M_PI);

		Vector3 ToColor(IntVector3 v) { return MakeVector3(v) / 255.f; }

		/** Blocks between the eye and one's own body. With 1, as in ZeroSpades, the gun hides it. */
		constexpr float BehindEye = 0.5f;

		/** From the voxels of a body part to its joint. */
		Matrix4 Voxels() { return Matrix4::Scale(-0.1f, -0.1f, 0.1f); }

		/** Boxes will do where a player is not much higher than 20 pixels. */
		bool IsFar(const Camera &cam, Vector3 position) {
			return cam.ToView(position).z * cam.tanY > 28.f;
		}

		/** Whether something of this size may be in the picture. */
		bool IsInView(const Camera &cam, Vector3 center, float radius, float distance) {
			const Vector3 v = cam.ToView(center);
			if (v.z < -radius || v.x * v.x + v.z * v.z > (distance + radius) * (distance + radius))
				return false;
			// the borders of the picture are slanted, so go a little further
			return fabsf(v.x) < v.z * cam.tanX + radius * sqrtf(1.f + cam.tanX * cam.tanX) &&
			       fabsf(v.y) < v.z * cam.tanY + radius * sqrtf(1.f + cam.tanY * cam.tanY);
		}
	} // namespace

	/** What players consist of. */
	struct Bodies::Parts {
		Model head, torso, torsoCrouch, arms, leg, legCrouch, arm;
		Model rifle, smg, shotgun, spade, block, grenade, intel;

		explicit Parts(const Assets &a)
		    : head(a.GetModel(ModelId::Head)), torso(a.GetModel(ModelId::Torso)),
		      torsoCrouch(a.GetModel(ModelId::TorsoCrouch)), arms(a.GetModel(ModelId::Arms)),
		      leg(a.GetModel(ModelId::Leg)), legCrouch(a.GetModel(ModelId::LegCrouch)),
		      arm(a.GetModel(ModelId::Arm)), rifle(a.GetModel(ModelId::Rifle)),
		      smg(a.GetModel(ModelId::Smg)), shotgun(a.GetModel(ModelId::Shotgun)),
		      spade(a.GetModel(ModelId::Spade)), block(a.GetModel(ModelId::Block)),
		      grenade(a.GetModel(ModelId::Grenade)), intel(a.GetModel(ModelId::Intel)) {}

		/** The same as boxes. */
		explicit Parts(const Parts &p)
		    : head(p.head.GetBox()), torso(p.torso.GetBox()), torsoCrouch(p.torsoCrouch.GetBox()),
		      arms(p.arms.GetBox()), leg(p.leg.GetBox()), legCrouch(p.legCrouch.GetBox()),
		      arm(p.arm.GetBox()), rifle(p.rifle.GetBox()), smg(p.smg.GetBox()),
		      shotgun(p.shotgun.GetBox()), spade(p.spade.GetBox()), block(p.block.GetBox()),
		      grenade(p.grenade.GetBox()), intel(p.intel.GetBox()) {}
	};

	struct Bodies::Models {
		Parts near, far;
		Model base;

		explicit Models(const Assets &a)
		    : near(a), far(near), base(a.GetModel(ModelId::Base)) {}
	};

	Bodies::Bodies(const Assets &assets) : models(new Models(assets)) {}
	Bodies::~Bodies() {}

	void Bodies::Update(float dt, World &world) {
		states.resize(world.GetNumPlayerSlots());
		for (std::size_t i = 0; i < states.size(); i++) {
			auto player = world.GetPlayer(static_cast<unsigned int>(i));
			State &state = states[i];
			if (!player) {
				state = State();
				continue;
			}
			const bool sprints = player->GetInput().sprint && player->IsAlive();
			state.sprint =
			  std::max(0.f, std::min(state.sprint + dt * (sprints ? 4.f : -3.f), 1.f));
			state.flash = std::max(state.flash - dt, 0.f);
		}
	}

	float Bodies::GetSprintState(Player &player) const {
		const std::size_t i = static_cast<std::size_t>(player.GetId());
		return i < states.size() ? states[i].sprint : 0.f;
	}

	void Bodies::WeaponFired(Player &player) {
		const std::size_t i = static_cast<std::size_t>(player.GetId());
		if (i < states.size())
			states[i].flash = 0.05f;
	}

	Bodies::Pose Bodies::GetPose(Player &p) const {
		const Vector3 front = p.GetSmoothFront();
		const float yaw = atan2f(front.y, front.x) + Pi * .5f;
		const float pitch = -atan2f(front.z, sqrtf(front.x * front.x + front.y * front.y));
		const PlayerInput input = p.GetInput();
		const Matrix4 lower =
		  Matrix4::Translate(p.GetOrigin()) * Matrix4::Rotate(MakeVector3(0, 0, 1), yaw);

		Pose pose;
		const float swing = sinf(p.GetWalkAnimationProgress() * Pi * 2.f) * 3.f;
		const float ahead = Vector3::Dot(p.GetVelocity(), p.GetFront2D()) * swing,
		            aside = Vector3::Dot(p.GetVelocity(), p.GetRight()) * swing;
		for (int i = 0; i < 2; i++) {
			const float side = i ? -1.f : 1.f;
			pose.legs[i] = lower *
			               Matrix4::Translate(side * -0.25f, input.crouch ? 0.25f : 0.f,
			                                  input.crouch ? -0.05f : -0.1f) *
			               Matrix4::Rotate(MakeVector3(1, 0, 0), side * ahead) *
			               Matrix4::Rotate(MakeVector3(0, 1, 0), side * aside);
		}
		pose.torso = lower * Matrix4::Translate(0.f, 0.f, input.crouch ? -0.5f : -1.f);

		const bool isAiming = p.GetTool() == Player::ToolWeapon && p.GetWeaponInput().secondary;
		const float breath = isAiming ? 0.f : sinf(p.GetWorld().GetTime());
		pose.head = pose.torso * Matrix4::Translate(0.f, 0.f, input.crouch ? -0.05f : 0.f) *
		            Matrix4::Rotate(MakeVector3(1, 0, 0), pitch - breath * 0.005f);

		float armPitch = pitch + breath * 0.0075f - GetSprintState(p) * 0.9f;
		switch (p.GetTool()) {
			case Player::ToolSpade: {
				const float bash = p.GetTimeToNextSpade(), dig = p.GetTimeToNextDig();
				if (bash > 0.f)
					armPitch -= std::min(bash / 0.2f, 1.f);
				else if (p.GetWeaponInput().secondary && dig > 0.f)
					armPitch -= 1.f - std::min(dig, 1.f);
				break;
			}
			case Player::ToolBlock:
				armPitch -= std::max(0.f, std::min(p.GetTimeToNextBlock() * 2.f, 1.f));
				break;
			case Player::ToolWeapon: // recoil
				armPitch += std::max(p.GetWeapon().TimeToNextFire(), 0.f);
				break;
			case Player::ToolGrenade: // swing back for the throw
				if (p.IsCookingGrenade())
					armPitch += std::max(p.GetGrenadeCookTime(), 0.f) * Pi / 6.f;
				break;
		}
		if (armPitch < 0.f)
			armPitch = std::max(armPitch, -Pi * .5f) * .9f;
		pose.arms = pose.torso * Matrix4::Translate(0.f, 0.f, input.crouch ? 0.f : 0.1f) *
		            Matrix4::Rotate(MakeVector3(1, 0, 0), armPitch);
		return pose;
	}

	Vector3 Bodies::GetMuzzle(Player &p) const {
		Vector3 place = MakeVector3(0.35f, -1.85f, -0.125f);
		if (p.GetWeaponType() == SMG_WEAPON)
			place = MakeVector3(0.35f, -1.4f, -0.125f);
		else if (p.GetWeaponType() == SHOTGUN_WEAPON)
			place = MakeVector3(0.35f, -1.55f, -0.15f);
		return (GetPose(p).arms * place).GetXYZ();
	}

	Vector3 Bodies::GetEjectPosition(Player &p) const {
		return (GetPose(p).arms *
		        MakeVector3(0.35f, p.GetWeaponType() == SMG_WEAPON ? -0.8f : -0.7f, -0.125f))
		  .GetXYZ();
	}

	template <class Fn>
	void Bodies::ForEachPart(World &world, Player &p, const Parts &parts, Fn draw) const {
		const Vector3 color = ToColor(p.GetColor()), none = MakeVector3(0, 0, 0);
		const bool crouch = p.GetInput().crouch;
		const Pose pose = GetPose(p);
		const Matrix4 voxels = Voxels();
		for (const Matrix4 &leg : pose.legs)
			draw(crouch ? parts.legCrouch : parts.leg, leg * voxels, color);
		draw(crouch ? parts.torsoCrouch : parts.torso, pose.torso * voxels, color);
		draw(parts.arms, pose.arms * voxels, color);
		draw(parts.head, pose.head * voxels, color);

		const Matrix4 hands = pose.arms * Matrix4::Translate(0.35f, -1.f, 0.f);
		const Matrix4 turned = hands * Matrix4::Scale(-0.05f, -0.05f, 0.05f),
		              straight = hands * Matrix4::Scale(0.05f);
		switch (p.GetTool()) {
			case Player::ToolSpade: draw(parts.spade, turned, none); break;
			case Player::ToolBlock: draw(parts.block, straight, ToColor(p.GetBlockColor())); break;
			case Player::ToolGrenade: draw(parts.grenade, straight, none); break;
			case Player::ToolWeapon:
				draw(p.GetWeaponType() == SMG_WEAPON       ? parts.smg
				     : p.GetWeaponType() == SHOTGUN_WEAPON ? parts.shotgun
				                                           : parts.rifle,
				     turned, none);
				break;
		}

		// what they carry on their back
		auto mode = world.GetMode();
		if (mode && mode->ModeType() == IGameMode::m_CTF && p.GetTeamId() < 2) {
			const CTFGameMode::Team &team =
			  static_cast<CTFGameMode &>(*mode).GetTeam(p.GetTeamId());
			if (team.hasIntel && team.carrier == static_cast<unsigned int>(p.GetId()))
				draw(parts.intel, pose.torso * Matrix4::Translate(0.f, 0.6f, 0.5f) * voxels,
				     ToColor(world.GetTeam(1 - p.GetTeamId()).color));
		}
	}

	template <class Fn> void Bodies::ForEachObject(World &world, Fn draw) const {
		auto mode = world.GetMode();
		if (!mode)
			return;
		if (mode->ModeType() == IGameMode::m_CTF) {
			CTFGameMode &ctf = static_cast<CTFGameMode &>(*mode);
			for (int i = 0; i < 2; i++) {
				const CTFGameMode::Team &team = ctf.GetTeam(i);
				draw(models->base, team.basePos, .3f, world.GetTeam(i).color);
				if (!ctf.GetTeam(1 - i).hasIntel)
					draw(models->near.intel, team.flagPos, .1f, world.GetTeam(i).color);
			}
		} else {
			TCGameMode &tc = static_cast<TCGameMode &>(*mode);
			for (int i = 0; i < tc.GetNumTerritories(); i++) {
				const TCGameMode::Territory &t = tc.GetTerritory(i);
				draw(models->base, t.pos, .3f,
				     t.ownerTeamId >= 2 ? IntVector3::Make(255, 255, 255)
				                        : world.GetTeam(t.ownerTeamId).color);
			}
		}
	}

	void Bodies::DrawObjects(ModelRenderer &renderer, const Camera &cam, World &world,
	                         const SurfaceMap &surface, float distance) const {
		ForEachObject(world, [&](const Model &model, Vector3 position, float scale, IntVector3 color) {
			if (!IsInView(cam, position, 4.f, distance))
				return;
			renderer.LightLike(surface, position - MakeVector3(0.f, 0.f, 0.5f));
			renderer.Add(model, Matrix4::Translate(position) * Matrix4::Scale(scale),
			             ToColor(color));
		});
	}

	bool Bodies::IsInWay(World &world, const Corpses &corpses, Vector3 from, Vector3 to, int viewer,
	                     int other) const {
		const Vector3 way = to - from;
		for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
			const int id = static_cast<int>(i);
			auto player = world.GetPlayer(static_cast<unsigned int>(i));
			if (!player || id == viewer || id == other || player->IsSpectator() || !player->IsAlive())
				continue;
			// all of somebody is less than 2 blocks from their middle
			if (PoweredDistanceToLine(player->GetEye() + MakeVector3(0.f, 0.f, .9f), from, way) > 4.f)
				continue;
			// what a bullet can hit
			Player::HitBoxes boxes = player->GetHitBoxes();
			for (spades::OBB3 *box : {&boxes.head, &boxes.torso, &boxes.limbs[0], &boxes.limbs[1],
			                          &boxes.limbs[2]}) {
				Vector3 hit;
				if (box->RayCast(from, way, &hit) &&
				    (hit - from).GetPoweredLength() < way.GetPoweredLength())
					return true;
			}
		}
		for (const auto &corpse : corpses.GetAll())
			if (corpse->IsInWay(from, way))
				return true;
		// Tents and intel have rough shapes of a few boxes, for their shadows.
		bool inWay = false;
		ForEachObject(world, [&](const Model &model, Vector3 position, float scale, IntVector3) {
			if (inWay || PoweredDistanceToLine(position, from, way) > 64.f)
				return;
			// the line as the model sees it
			const Vector3 start = (from - position) * (1.f / scale), step = way * (1.f / scale);
			const float starts[3] = {start.x, start.y, start.z}, steps[3] = {step.x, step.y, step.z};
			for (const Model::Part &part : model.GetParts()) {
				const float low[3] = {part.low.x, part.low.y, part.low.z},
				            size[3] = {part.size.x, part.size.y, part.size.z};
				// the piece of the line that is between the sides of the box on every axis
				float enter = 0.f, leave = 1.f;
				for (int k = 0; k < 3; k++) {
					if (fabsf(steps[k]) < 1e-4f) {
						if (starts[k] < low[k] || starts[k] > low[k] + size[k])
							leave = -1.f;
						continue;
					}
					const float a = (low[k] - starts[k]) / steps[k],
					            b = (low[k] + size[k] - starts[k]) / steps[k];
					enter = std::max(enter, std::min(a, b));
					leave = std::min(leave, std::max(a, b));
				}
				if (enter <= leave) {
					inWay = true;
					return;
				}
			}
		});
		return inWay;
	}

	void Bodies::DrawBody(ModelRenderer &renderer, const Camera &cam, World &world,
	                      Player &player) const {
		ForEachPart(world, player, IsFar(cam, player.GetEye()) ? models->far : models->near,
		            [&](const Model &model, const Matrix4 &matrix, const Vector3 &color) {
			            renderer.Add(model, matrix, color);
		            });
	}

	void Bodies::Draw(ModelRenderer &renderer, const Camera &cam, World &world,
	                  const Corpses &corpses, const SurfaceMap &surface,
	                  const Atmosphere &atmosphere, int hidden, float distance) const {
		DrawObjects(renderer, cam, world, surface, distance);

		// One kind of work after the other for all of them: each fits into the CPU's cache
		// for code, but not all together.
		struct Shown {
			const Model *model;
			Matrix4 matrix;
			Vector3 color, light, lamps;
			bool visible;
		};
		struct Cast {
			Vector3 top;
			float distance;
			std::size_t first, end;
		};
		static std::vector<Shown> shown;
		static std::vector<Cast> casts;
		shown.clear();
		casts.clear();
		const auto addShadow = [&](Vector3 top, std::size_t firstPart) {
			const float dx = top.x - cam.x, dy = top.y - cam.y;
			casts.push_back({top, sqrtf(dx * dx + dy * dy), firstPart, shown.size()});
		};
		const auto isShadowInView = [&](Vector3 top) {
			return !atmosphere.IsNight() && IsInView(cam, top + MakeVector3(0, 2, 2), 4.5f,
			                std::min(distance, +Shadow::MaxDistance));
		};
		for (std::size_t i = 0; i < world.GetNumPlayerSlots(); i++) {
			auto p = world.GetPlayer(static_cast<unsigned int>(i));
			if (!p || p->IsSpectator() || !p->IsAlive())
				continue;
			const Vector3 eye = p->GetEye();
			// One sees one's own shadow, which the PC version leaves out.
			const bool isHidden = p->GetId() == hidden;
			const bool visible = !isHidden && IsInView(cam, eye, 3.5f, distance);
			const bool seesSelf =
			  isHidden && IsInView(cam, eye + MakeVector3(0, 0, 1.2f), 1.8f, distance);
			const bool hasShadow = isShadowInView(eye);
			if (!visible && !seesSelf && !hasShadow)
				continue;
			const Vector3 light = surface.LightAt(eye), lamps = renderer.GetLamps(surface, eye);
			const std::size_t firstPart = shown.size();
			if (visible || hasShadow)
				ForEachPart(world, *p, IsFar(cam, eye) ? models->far : models->near,
				            [&](const Model &model, const Matrix4 &matrix, const Vector3 &color) {
					            shown.push_back({&model, matrix, color, light, lamps, visible});
				            });
			if (hasShadow)
				addShadow(eye, firstPart);
			if (seesSelf) {
				// what one sees of oneself: the arms are up to `ViewWeapon`, and all of it is
				// far enough behind the eye to look past it
				const Matrix4 behind = Matrix4::Translate(p->GetFront2D() * -BehindEye);
				const Vector3 color = ToColor(p->GetColor());
				const bool crouch = p->GetInput().crouch;
				const Pose pose = GetPose(*p);
				const Parts &parts = models->near;
				// The edge of the beam is on the feet, and the rest gets less than the hands. Without
				// depth, parts that are hidden would shine through, and this close one would see it.
				// But then the light of the ground behind the legs shines on them as well.
				Vector3 lit = lamps;
				if (atmosphere.IsNight())
					lit = renderer.CanHideLight() ? lamps + surface.CloseLight() * .4f
					                              : MakeVector3(0.f, 0.f, 0.f);
				for (const Matrix4 &leg : pose.legs)
					shown.push_back({crouch ? &parts.legCrouch : &parts.leg, behind * leg * Voxels(), color,
					                 light, lit, true});
				shown.push_back({crouch ? &parts.torsoCrouch : &parts.torso,
				                 behind * pose.torso * Voxels(), color, light, lit, true});
			}
			if (!isHidden && i < states.size() && states[i].flash > 0.f) {
				renderer.SetLight(MakeVector3(1.f, 1.f, 1.f));
				if (atmosphere.IsNight())
					renderer.SetLamps(MakeVector3(1.f, 1.f, 1.f));
				renderer.AddDot(GetMuzzle(*p), 0.3f, RGBA(255, 210, 120));
			}
		}
		for (const auto &corpse : corpses.GetAll()) {
			const Vector3 center = corpse->GetCenter(), top = center - MakeVector3(0, 0, 1.f);
			const bool visible = IsInView(cam, center, 2.f, distance), hasShadow = isShadowInView(top);
			if (!visible && !hasShadow)
				continue;
			const Vector3 light = surface.LightAt(center - MakeVector3(0, 0, .5f)),
			              lamps = renderer.GetLamps(surface, center - MakeVector3(0, 0, .5f));
			const Parts &parts = IsFar(cam, center) ? models->far : models->near;
			const std::size_t firstPart = shown.size();
			const auto add = [&](const Model &model, const Matrix4 &matrix) {
				shown.push_back({&model, matrix * Matrix4::Scale(.1f), corpse->GetColor(), light, lamps,
				                 visible});
			};
			const Corpse::Pose pose = corpse->GetPose();
			add(parts.torso, pose.torso);
			add(parts.head, pose.head);
			for (int i = 0; i < 2; i++) {
				add(parts.arm, pose.arms[i]);
				add(parts.leg, pose.legs[i]);
			}
			if (hasShadow)
				addShadow(top, firstPart);
		}
		for (const Shown &s : shown) {
			if (!s.visible)
				continue;
			renderer.SetLight(s.light);
			renderer.SetLamps(s.lamps);
			renderer.Add(*s.model, s.matrix, s.color);
		}
		for (const Cast &cast : casts) {
			Shadow shadow(surface, cast.top, cast.distance);
			for (std::size_t i = cast.first; i < cast.end; i++)
				shadow.Add(*shown[i].model, shown[i].matrix);
			shadow.Draw(renderer, cam, atmosphere);
		}
	}
} // namespace ps2
