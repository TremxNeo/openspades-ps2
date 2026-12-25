// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "model.h"

#include <algorithm>
#include <cmath>
#include <map>

#include <Core/MemoryStream.h>

#include "clip.h"

using spades::Handle;
using spades::MakeVector3;
using spades::Matrix4;
using spades::Vector3;
using spades::VoxelModel;

namespace ps2 {
	namespace {
		constexpr float NearClip = 0.05f;
	}

	std::vector<SolidVertex> ModelRenderer::triangles;

	namespace {
		Handle<VoxelModel> LoadModel(Assets::Blob kv6) {
			spades::MemoryStream stream(reinterpret_cast<const char *>(kv6.data), kv6.size);
			return VoxelModel::LoadKV6(stream);
		}
	} // namespace

	Model::Model(Assets::Blob kv6) : Model(*LoadModel(kv6)) {}

	Model::Model(const VoxelModel &voxels) {
		const VoxelModel *model = &voxels;
		// (0, 0, 0) is the centre of voxel (0, 0, 0), as in GLVoxelModel
		origin = model->GetOrigin() - 0.5f;

		const int size[3] = {model->GetWidth(), model->GetHeight(), model->GetDepth()};
		constexpr uint32_t Open = 0xff000000U; // no face here

		for (int direction = 0; direction < 6; direction++) {
			firstFace[direction] = static_cast<int>(faces.size());
			const int axis = direction >> 1, step = (direction & 1) ? 1 : -1;
			const int uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
			const int us = size[uAxis], vs = size[vAxis];
			std::vector<uint32_t> layer(us * vs);

			for (int a = 0; a < size[axis]; a++) {
				for (int v = 0; v < vs; v++)
					for (int u = 0; u < us; u++) {
						int p[3];
						p[axis] = a;
						p[uAxis] = u;
						p[vAxis] = v;
						uint32_t &cell = layer[v * us + u];
						cell = Open;
						if (!model->IsSolid(p[0], p[1], p[2]))
							continue;
						const uint32_t color = model->GetColor(p[0], p[1], p[2]) & 0xffffff;
						p[axis] += step;
						if (!model->IsSolid(p[0], p[1], p[2]))
							cell = color;
					}

				// grow each face as wide and then as high as its colour goes
				for (int v = 0; v < vs; v++)
					for (int u = 0; u < us; u++) {
						const uint32_t color = layer[v * us + u];
						if (color == Open)
							continue;
						int w = 1, h = 1;
						while (u + w < us && layer[v * us + u + w] == color)
							w++;
						for (bool same = true; same && v + h < vs;) {
							for (int i = 0; i < w; i++)
								if (layer[(v + h) * us + u + i] != color)
									same = false;
							if (same)
								h++;
						}
						for (int j = 0; j < h; j++)
							for (int i = 0; i < w; i++)
								layer[(v + j) * us + u + i] = Open;

						Face face;
						face.color = color;
						face.from[axis] = face.to[axis] =
						  static_cast<uint8_t>(a + (step > 0 ? 1 : 0));
						face.from[uAxis] = static_cast<uint8_t>(u);
						face.to[uAxis] = static_cast<uint8_t>(u + w);
						face.from[vAxis] = static_cast<uint8_t>(v);
						face.to[vAxis] = static_cast<uint8_t>(v + h);
						faces.push_back(face);
					}
			}
		}
		firstFace[6] = static_cast<int>(faces.size());
		faces.shrink_to_fit();
		Measure();
	}

	void Model::Measure() {
		for (const Face &face : faces)
			for (int i = 0; i < 3; i++) {
				low[i] = std::min(low[i], face.from[i]);
				high[i] = std::max(high[i], face.to[i]);
			}
	}

	Model Model::GetBox() const {
		Model box;
		box.origin = origin;
		for (int direction = 0; direction < 6; direction++) {
			const int axis = direction >> 1;
			box.firstFace[direction] = direction;
			Face side;
			std::copy(low, low + 3, side.from);
			std::copy(high, high + 3, side.to);
			if (direction & 1)
				side.from[axis] = high[axis];
			else
				side.to[axis] = low[axis];

			// the colour with the largest area
			std::map<uint32_t, int> areas;
			side.color = 0;
			for (int i = firstFace[direction]; i < firstFace[direction + 1]; i++) {
				const Face &face = faces[i];
				areas[face.color] += (face.to[(axis + 1) % 3] - face.from[(axis + 1) % 3]) *
				                     (face.to[(axis + 2) % 3] - face.from[(axis + 2) % 3]);
				if (areas[face.color] > areas[side.color])
					side.color = face.color;
			}
			box.faces.push_back(side);
		}
		box.firstFace[6] = 6;
		box.Measure();
		return box;
	}

	ModelRenderer::ModelRenderer(const Camera &cam, const Atmosphere &atmosphere)
	    : scaleX(ViewW * 0.5f / cam.tanX), scaleY(ViewH * 0.5f / cam.tanY), cam(cam),
	      atmosphere(atmosphere) {
		triangles.clear();
	}

	void ModelRenderer::Add(const Model &model, const Matrix4 &matrix, Vector3 customColor) {
		// model axes and origin in camera space
		Vector3 axes[3], worldAxes[3];
		const Vector3 eye = MakeVector3(cam.x, cam.y, cam.z);
		for (int i = 0; i < 3; i++) {
			worldAxes[i] = matrix.GetAxis(i);
			axes[i] = cam.ToView(eye + worldAxes[i]);
		}
		const Vector3 origin =
		  cam.ToView(matrix.GetOrigin()) + axes[0] * model.origin.x + axes[1] * model.origin.y +
		  axes[2] * model.origin.z;

		// Most models are either wholly in view, and need no clipping, or not at all.
		const ViewClipper clipper(cam, NearClip);
		Corner corners[8];
		for (int i = 0; i < 8; i++) {
			const Vector3 v = origin + axes[0] * ((i & 1) ? model.high[0] : model.low[0]) +
			                  axes[1] * ((i & 2) ? model.high[1] : model.low[1]) +
			                  axes[2] * ((i & 4) ? model.high[2] : model.low[2]);
			corners[i] = {v.x, v.y, v.z, 0.f, 0.f};
		}
		const ViewClipper::Side side = clipper.Check(corners, 8);
		if (side == ViewClipper::Side::Outside)
			return;
		const bool inside = side == ViewClipper::Side::Inside;

		const uint32_t custom = RGBA(static_cast<uint32_t>(customColor.x * 255.f),
		                             static_cast<uint32_t>(customColor.y * 255.f),
		                             static_cast<uint32_t>(customColor.z * 255.f));
		const Vector3 away = matrix.GetOrigin() - eye;
		const float distance = sqrtf(away.x * away.x + away.y * away.y);

		for (int direction = 0; direction < 6; direction++) {
			const int axis = direction >> 1;
			const int uAxis = (axis + 1) % 3, vAxis = (axis + 2) % 3;
			const float sign = (direction & 1) ? 1.f : -1.f;
			// brightness as in SWModelRenderer: light from above and one side
			const Vector3 sun = MakeVector3(0.f, -0.707f, -0.707f);
			const Vector3 &normal = worldAxes[axis];
			const float bright =
			  192.f + 62.f * sign * Vector3::Dot(normal, sun) / normal.GetLength();
			const uint32_t red = static_cast<uint32_t>(bright * light.x),
			               green = static_cast<uint32_t>(bright * light.y),
			               blue = static_cast<uint32_t>(bright * light.z);
			auto shade = [&](uint32_t color) {
				if (color == 0)
					color = custom;
				return atmosphere.Fog(RGBA((color & 0xff) * red >> 8, ((color >> 8) & 0xff) * green >> 8,
				                           ((color >> 16) & 0xff) * blue >> 8),
				                      distance);
			};
			uint32_t lastColor = 0, lastShade = shade(0);

			// A face is seen from its front if the eye is on that side of its plane.
			const Vector3 facing = axes[axis] * sign;

			const Model::Face *face = model.faces.data() + model.firstFace[direction];
			const Model::Face *const end = model.faces.data() + model.firstFace[direction + 1];
			for (; face != end; face++) {
				Vector3 a = origin + axes[0] * face->from[0] + axes[1] * face->from[1] +
				            axes[2] * face->from[2];
				if (Vector3::Dot(a, facing) >= 0.f)
					continue;
				// a hair larger, to cover the cracks between merged faces of different sizes
				constexpr float Overlap = 0.02f;
				a -= (axes[uAxis] + axes[vAxis]) * Overlap;
				const Vector3 u = axes[uAxis] * (face->to[uAxis] - face->from[uAxis] + 2.f * Overlap);
				const Vector3 v = axes[vAxis] * (face->to[vAxis] - face->from[vAxis] + 2.f * Overlap);
				const Vector3 b = a + u, c = b + v, d = a + v;
				if (face->color != lastColor) {
					lastColor = face->color;
					lastShade = shade(lastColor);
				}
				if (inside) {
					const SolidVertex first = Project(a, lastShade), third = Project(c, lastShade);
					const SolidVertex quad[6] = {first, Project(b, lastShade), third,
					                             first, third, Project(d, lastShade)};
					triangles.insert(triangles.end(), quad, quad + 6);
					continue;
				}

				Corner polygon[MaxClipped] = {{a.x, a.y, a.z, 0.f, 0.f},
				                              {b.x, b.y, b.z, 0.f, 0.f},
				                              {c.x, c.y, c.z, 0.f, 0.f},
				                              {d.x, d.y, d.z, 0.f, 0.f}};
				const int n = clipper.Clip(polygon, 4);
				SolidVertex projected[MaxClipped];
				for (int i = 0; i < n; i++)
					projected[i] = Project(
					  MakeVector3(polygon[i].right, polygon[i].down, polygon[i].ahead), lastShade);
				for (int i = 2; i < n; i++) {
					triangles.push_back(projected[0]);
					triangles.push_back(projected[i - 1]);
					triangles.push_back(projected[i]);
				}
			}
		}
	}

	void ModelRenderer::AddDot(Vector3 position, float size, uint32_t color) {
		const Vector3 v = cam.ToView(position);
		if (v.z < 0.2f || fabsf(v.x) > v.z * cam.tanX * 1.4f || fabsf(v.y) > v.z * cam.tanY * 1.4f)
			return;
		float x, y;
		cam.ViewToScreen(v, x, y);
		const float q = 1.f / v.z;
		const float w = std::max(size * 0.5f * q * (ViewW * 0.5f) / cam.tanX, 1.f);
		const float h = std::max(size * 0.5f * q * (ViewH * 0.5f) / cam.tanY, 1.f);
		const float depth = std::min(q * depthScale, 1.f);
		color = atmosphere.Fog(RGBA(static_cast<uint32_t>((color & 0xff) * light.x),
		                            static_cast<uint32_t>(((color >> 8) & 0xff) * light.y),
		                            static_cast<uint32_t>(((color >> 16) & 0xff) * light.z),
		                            color >> 24),
		                       sqrtf(v.x * v.x + v.z * v.z));
		const SolidVertex corners[4] = {{x - w, y - h, depth, color},
		                                {x + w, y - h, depth, color},
		                                {x - w, y + h, depth, color},
		                                {x + w, y + h, depth, color}};
		for (int i : {0, 1, 2, 2, 1, 3})
			triangles.push_back(corners[i]);
	}

	void ModelRenderer::AddLine(Vector3 a, Vector3 b, float width, uint32_t color) {
		Vector3 from = cam.ToView(a), to = cam.ToView(b);
		if (from.z < NearClip && to.z < NearClip)
			return;
		if (from.z < NearClip)
			from += (to - from) * ((NearClip - from.z) / (to.z - from.z));
		if (to.z < NearClip)
			to += (from - to) * ((NearClip - to.z) / (from.z - to.z));

		float x0, y0, x1, y1;
		cam.ViewToScreen(from, x0, y0);
		cam.ViewToScreen(to, x1, y1);
		// clip to somewhat more than the picture: the GS only takes 2048 pixels each way
		const float dx = x1 - x0, dy = y1 - y0;
		float start = 0.f, end = 1.f;
		auto clip = [&](float position, float delta, float lo, float hi) {
			if (delta == 0.f) {
				if (position < lo || position > hi)
					end = -1.f;
				return;
			}
			const float t0 = (lo - position) / delta, t1 = (hi - position) / delta;
			start = std::max(start, std::min(t0, t1));
			end = std::min(end, std::max(t0, t1));
		};
		clip(x0, dx, -32.f, ViewW + 32.f);
		clip(y0, dy, -32.f, ViewH + 32.f);
		if (start >= end)
			return;

		const float length = sqrtf(dx * dx + dy * dy);
		if (length < 0.01f)
			return;
		const float nx = -dy / length * width * 0.5f, ny = dx / length * width * 0.5f;
		// 1/z is linear along the line in the picture
		const float q0 = std::min(depthScale / from.z, 1.f), q1 = std::min(depthScale / to.z, 1.f);
		const float xs = x0 + dx * start, ys = y0 + dy * start, qs = q0 + (q1 - q0) * start;
		const float xe = x0 + dx * end, ye = y0 + dy * end, qe = q0 + (q1 - q0) * end;
		const SolidVertex corners[4] = {{xs - nx, ys - ny, qs, color},
		                                {xs + nx, ys + ny, qs, color},
		                                {xe - nx, ye - ny, qe, color},
		                                {xe + nx, ye + ny, qe, color}};
		for (int i : {0, 1, 2, 2, 1, 3})
			triangles.push_back(corners[i]);
	}
} // namespace ps2
