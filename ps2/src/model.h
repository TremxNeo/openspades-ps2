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
	/**
	 * A KV6 model as flat rectangles: neighbouring voxel faces with the same colour
	 * and direction are drawn as one.
	 */
	class Model {
	public:
		explicit Model(Assets::Blob kv6);
		/** No side of the model may be longer than 255 voxels. */
		explicit Model(const spades::VoxelModel &voxels);

		int GetNumFaces() const { return static_cast<int>(faces.size()); }

		/** A box of the same size, with the main colour of each side. For far away. */
		Model GetBox() const;

	private:
		Model() {}
		friend class ModelRenderer;

		/** Opposite corners, in voxels. They are equal along the face's axis. */
		struct Face {
			uint8_t from[3], to[3];
			/** GS order; 0 is drawn in the model's custom colour. */
			uint32_t color;
		};
		/** Sorted by direction: -x, +x, -y, +y, -z, +z. */
		std::vector<Face> faces;
		int firstFace[7];
		spades::Vector3 origin;
		/** The smallest box around all faces. */
		uint8_t low[3] = {255, 255, 255}, high[3] = {0, 0, 0};

		void Measure();
	};

	/** Collects model faces as triangles for `Gfx::Triangles`. */
	class ModelRenderer {
	public:
		ModelRenderer(const Camera &cam, const Atmosphere &atmosphere);

		/** For what is held right in front of the eye, instead of `WorldDepth`. */
		static constexpr float HeldDepth = 0.05f;
		void SetDepth(float d) { depthScale = d; }

		/** For what is added next, for each colour. */
		void SetLight(spades::Vector3 l) { light = l; }

		/** `matrix` places the model in the world. */
		void Add(const Model &model, const spades::Matrix4 &matrix,
		         spades::Vector3 customColor = spades::MakeVector3(0, 0, 0));
		/** A flat square facing the viewer. */
		void AddDot(spades::Vector3 position, float size, uint32_t color);
		/** A line of constant `width` in pixels. */
		void AddLine(spades::Vector3 a, spades::Vector3 b, float width, uint32_t color);

		const std::vector<SolidVertex> &GetTriangles() const { return triangles; }
		void Clear() { triangles.clear(); }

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
		spades::Vector3 light = spades::MakeVector3(1.f, 1.f, 1.f);
		static std::vector<SolidVertex> triangles;
	};
} // namespace ps2
