// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include <Core/Math.h>
#include <Core/VoxelModel.h>

#include "assets.h"
#include "atmosphere.h"
#include "camera.h"
#include "gfx.h"

namespace ps2 {
	class SurfaceMap;

	/**
	 * A KV6 model as flat rectangles: neighbouring voxel faces with the same colour
	 * and direction are drawn as one.
	 */
	class Model {
	public:
		explicit Model(Assets::Blob kv6);
		/** No side of the model may be longer than 255 voxels. */
		explicit Model(const spades::VoxelModel &voxels);

		/** A box of the same size, with the main colour of each side. For far away. */
		Model GetBox() const;

		/** Its rough shape, for the matrix that places the model. The largest part comes first. */
		struct Part {
			spades::Vector3 low, size;
		};
		/** This takes a while, so only models from files have parts from the beginning. */
		void FindParts(const spades::VoxelModel &voxels);
		const std::vector<Part> &GetParts() const { return parts; }

	private:
		Model() {}
		friend class ModelRenderer;

		/** What DMA can take. If there are fewer, the last one is in it more than once. */
		struct alignas(16) Four {
			ModelFace faces[4];
		};
		std::vector<Four> fours;
		/**
		 * The first of the `fours` for each direction: -x, +x, -y, +y, -z, +z. In those they
		 * are sorted by where they are on that axis.
		 */
		int first[7];

		/** Which of a face's numbers says where it is on the axis that it looks along. */
		static int Across(int axis) { return axis == 2 ? 2 : 0; }
		/** Which axis of the model the numbers of a face are for. */
		static int Axis(int axis, int i) { return axis == 1 && i < 2 ? 1 - i : i; }

		/** Sorts `faces` in as the next direction. */
		void AddDirection(int direction, const std::vector<ModelFace> &faces);
		/** To be called after the last one. */
		void Finish();
		/**
		 * The rest of what `ModelRenderer` needs, for VU0: from the origin to the first voxel and
		 * to the middle of all faces, half of their size, and 1 divided by `brightest`.
		 */
		struct alignas(16) Shape {
			float first[4], middle[4], half[4], perBrightest[4];
		} shape;
		spades::Vector3 origin;
		/** The smallest box around all faces. */
		uint8_t low[3] = {255, 255, 255}, high[3] = {0, 0, 0};
		/** The most red, green and blue of any face. More than 255 would not fit into the GS. */
		uint8_t brightest[3] = {1, 1, 1};
		std::vector<Part> parts;
	};

	/** Things that are only for one frame, and keep their memory for the next one. */
	template <class T> class Pile {
		std::vector<T> room;
		int count = 0;

	public:
		/** Where the next `more` can be put. */
		T *Reserve(int more) {
			if (count + more > static_cast<int>(room.size()))
				room.resize((count + more) * 2);
			return room.data() + count;
		}
		/** So many are there now. */
		void Add(int more) { count += more; }
		void Add(const T &one) {
			*Reserve(1) = one;
			count++;
		}
		void Clear() { count = 0; }
		int GetCount() const { return count; }
		const T *Get() const { return room.data(); }
		T *Get() { return room.data(); }
	};

	/** Collects models, and triangles, for `Gfx`. */
	class ModelRenderer {
	public:
		/** @param canHideLight is what `Gfx` says. */
		ModelRenderer(const Camera &cam, const Atmosphere &atmosphere, bool canHideLight = true);
		bool CanHideLight() const { return canHideLight; }

		/** For what is held right in front of the eye, instead of `WorldDepth`. */
		static constexpr float HeldDepth = 0.05f;
		void SetDepth(float d);

		/** For what is added next, for each colour. */
		void SetLight(spades::Vector3 l) {
			view.light[0] = l.x;
			view.light[1] = l.y;
			view.light[2] = l.z;
		}

		/**
		 * For the night: what lamps and flashes make of the light on what is added next, at most
		 * 1. `SetLight` is up to `Gfx::Darken` then, which only knows one's own flashlight.
		 */
		void SetLamps(spades::Vector3 light);
		/** Leaves only what `SetLamps` was for, as bright as that makes it, for `Gfx::Darken`. */
		void KeepLit();
		/** `SurfaceMap::LampsAt`, or nothing if one cannot see this place and `Gfx` does not know. */
		spades::Vector3 GetLamps(const SurfaceMap &surface, spades::Vector3 place) const;
		/** Both of them, for something in this place. */
		void LightLike(const SurfaceMap &surface, spades::Vector3 place);

		/**
		 * `matrix` places the model in the world. It may turn it and change its size, but not
		 * its shape.
		 */
		void Add(const Model &model, const spades::Matrix4 &matrix,
		         spades::Vector3 customColor = spades::MakeVector3(0, 0, 0));
		/**
		 * `count` faces that may be anywhere, and are only for this frame. Those that the GS
		 * can draw as they are go to VU1, and the others are clipped here.
		 */
		void AddFaces(const ModelFace *faces, int count, const ModelPlace &place,
		              const ModelBatch &batch);
		enum class Seen { Nothing, Part, All };
		/** How much one sees of a box, in voxels. `All` also means that the GS can draw it. */
		Seen CheckBox(const ModelPlace &place, const float (&low)[3], const float (&high)[3]) const;
		/** For such faces, which are only for this frame. */
		void AddBrief(const std::vector<ModelFace> &faces, const ModelPlace &place, ModelBatch batch);
		/** The same for faces that stay where they are, see `ModelBatch`. */
		void AddSimple(const ModelFace *faces, int count, const ModelPlace &place,
		               const ModelBatch &batch);
		/** Room to put faces together. */
		static std::vector<ModelFace> scratch[2];
		/** A flat square facing the viewer. */
		void AddDot(spades::Vector3 position, float size, uint32_t color);
		/** A line of constant `width` in pixels. */
		void AddLine(spades::Vector3 a, spades::Vector3 b, float width, uint32_t color);

		/** All that was added since the last time has only this colour, for `Gfx::Outline`. */
		void Flatten(spades::IntVector3 color);

		/** Everything so far. */
		Solids Get() const {
			const Pile<ModelBatch> &all = batches;
			return {places.Get(), all.Get(), all.GetCount(), triangles.data(),
			        static_cast<int>(triangles.size()), nullptr, 0, nullptr, 0};
		}
		void Clear() {
			triangles.clear();
			batches.Clear();
			places.Clear();
			numBrief = 0;
			flatBatches = flatTriangles = 0;
			lamps.clear();
		}

	private:
		SolidVertex Project(spades::Vector3 v, uint32_t color) const {
			const float q = 1.f / v.z;
			return {ViewW * 0.5f + v.x * q * scaleX, ViewH * 0.5f + v.y * q * scaleY,
			        std::min(q * depthScale, 1.f), color};
		}

		float scaleX, scaleY;
		float depthScale = WorldDepth;
		const Camera cam;
		const Atmosphere &atmosphere;
		const bool canHideLight;
		/** What the axes of the world are in camera space, and the eye: for VU0, as all of this. */
		struct alignas(16) View {
			float axes[3][4], eye[4];
			/**
			 * How far beside the middle something can be for each block ahead: at the edges of the
			 * picture, and for the GS. Then a 1 each time, and the least distances for that.
			 */
			float picture[4], guard[4], nearest[4], nearestForGuard[4];
			float fogColor[4], stepsPerBlock, mostSteps, unused[2];
			float light[4];
			/** For voxels with a custom colour: that times 255, and 1 divided by that. */
			float custom[4], perCustom[4];
		} view;
		/** The last one, which `view` still has. */
		spades::Vector3 customColor;
		void SetCustom(spades::Vector3 color);
		static std::vector<SolidVertex> triangles;
		static Pile<ModelBatch> batches;
		static Pile<ModelPlace> places;
		enum { MaxBrief = 512 };
		static Model::Four brief[MaxBrief];
		static int numBrief;
		/** The light of `SetLamps`, and how much was there before that. */
		struct Lamp {
			spades::Vector3 light;
			int batches, triangles;
		};
		static std::vector<Lamp> lamps;
		/** What `KeepLit` does to the depth, so that it is not behind itself. */
		static constexpr float Closer = 1.01f;
		/** How many of them `Flatten` is done with. */
		int flatBatches = 0, flatTriangles = 0;
	};
} // namespace ps2
