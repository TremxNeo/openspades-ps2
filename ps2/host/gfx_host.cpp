// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "gfx_host.h"
#include "../src/bricks.h"
#include "../src/clip.h"
#include "../src/grass.h"
#include "../src/water.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ps2 {
	namespace {
		/** Calls `fn(x, y, w0, w1, w2)` for every pixel centre inside a triangle. */
		template <class Fn>
		void Rasterize(float x0, float y0, float x1, float y1, float x2, float y2, Fn fn) {
			const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
			if (std::fabs(area) < 1.e-6f)
				return;
			const int left = std::max(0, (int)std::floor(std::min({x0, x1, x2})));
			const int right = std::min<int>(HostGfx::Width - 1, (int)std::ceil(std::max({x0, x1, x2})));
			const int top = std::max(0, (int)std::floor(std::min({y0, y1, y2})));
			const int bottom =
			  std::min<int>(HostGfx::Height - 1, (int)std::ceil(std::max({y0, y1, y2})));
			for (int y = top; y <= bottom; y++)
				for (int x = left; x <= right; x++) {
					const float px = x + 0.5f, py = y + 0.5f;
					const float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area;
					const float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area;
					const float w2 = 1.f - w0 - w1;
					if (w0 >= 0.f && w1 >= 0.f && w2 >= 0.f)
						fn(x, y, w0, w1, w2);
				}
		}

		uint32_t Mix(uint32_t a, uint32_t b, float t) {
			uint32_t out = 0;
			for (int i = 0; i < 32; i += 8) {
				const float v = ((a >> i) & 255) * (1.f - t) + ((b >> i) & 255) * t;
				out |= (uint32_t)(v + 0.5f) << i;
			}
			return out;
		}

		uint32_t Modulate(uint32_t a, uint32_t b) {
			uint32_t out = 0;
			for (int i = 0; i < 32; i += 8)
				out |= std::min(255U, (((a >> i) & 255) * ((b >> i) & 255)) >> 7) << i;
			return out;
		}
	} // namespace

	HostGfx::HostGfx() : color(Width * Height), depth(Width * Height) { Clear(); }

	void HostGfx::Clear() {
		SetSqueeze(1.f, 0.f);
		previous = color;
		std::fill(color.begin(), color.end(), 0x80000000U);
	}
	void HostGfx::SetSheet(std::vector<uint32_t> pixels, int width, int height) {
		sheet = std::move(pixels);
		sheetWidth = width;
		sheetHeight = height;
	}

	void HostGfx::Blend(int x, int y, uint32_t c, bool additive) {
		if (x < 0 || y < 0 || x >= Width || y >= Height)
			return;
		uint32_t &p = color[y * Width + x];
		const int a = c >> 24;
		uint32_t out = 0x80000000U;
		for (int i = 0; i < 24; i += 8) {
			const int s = (c >> i) & 255, d = (p >> i) & 255;
			const int v = additive ? d + ((s * a) >> 7) : (((s - d) * a) >> 7) + d;
			out |= (uint32_t)std::max(0, std::min(255, v)) << i;
		}
		p = out;
	}

	void HostGfx::Add(int x, int y, float z, uint32_t c) {
		const int at = y * Width + x;
		if (added[at] || (hidesLight && z < depth[at]))
			return;
		added[at] = true;
		Blend(x, y, c, true);
	}

	void HostGfx::Scene(const BlockScene &scene, const Solids &solids) {
		lastCam = scene.cam;
		const bool night = scene.atmosphere->IsNight();
		// where in a pixel each sample is, as in `Ps2Gfx::Scene`
		std::vector<uint32_t> sum;
		for (int sample = 0; sample < samples; sample++) {
			const float shiftX = SampleOffsets[samples - 1][sample][0] / 16.f,
			            shiftY = SampleOffsets[samples - 1][sample][1] / 16.f;
			std::fill(depth.begin(), depth.end(), 0.f);
			std::fill(color.begin(), color.end(),
			          RGBA(scene.atmosphere->fogColor.x, scene.atmosphere->fogColor.y,
			               scene.atmosphere->fogColor.z, night ? 0x80 : 0));
			for (int i = 0; i < scene.count; i++)
				Batch(scene, scene.batches[i], shiftX, shiftY);
			Solid(scene.nearFaces, scene.nearCount, shiftX, shiftY, true);
			ownAlpha = night;
			if (night) {
				Models(scene.cam, solids, shiftX, shiftY);
				Solid(solids.vertices, solids.vertexCount, shiftX, shiftY, true);
			}
			ownAlpha = false;
			Water(scene, shiftX, shiftY);
			Blades(scene, shiftX, shiftY);
			if (!night) {
				Models(scene.cam, solids, shiftX, shiftY);
				Solid(solids.vertices, solids.vertexCount, shiftX, shiftY, false);
			}
			Bricks(scene, solids, shiftX, shiftY);
			Dots(scene, solids, shiftX, shiftY);
			if (sample == 0)
				sum = color;
			else
				for (std::size_t i = 0; i < color.size(); i++)
					sum[i] = Mix(sum[i], color[i], 1.f / (sample + 1));
		}
		color = sum;
	}

	/** Whether one can see any of this polygon. */
	static bool IsInPicture(Camera cam, const spades::Vector3 (&v)[4]) {
		cam.tanX /= 1.5f; // `ViewClipper` leaves so much around the picture
		cam.tanY /= 1.5f;
		Corner corners[MaxClipped];
		for (int i = 0; i < 4; i++) {
			const spades::Vector3 &p = v[i < 2 ? i : 5 - i]; // around it, not across
			corners[i] = {p.x, p.y, p.z, 0.f, 0.f};
		}
		return ViewClipper(cam, 0.05f).Clip(corners, 4) >= 3;
	}

	void HostGfx::Batch(const BlockScene &scene, const BlockBatch &batch, float shiftX,
	                    float shiftY) {
		const FaceCorners c(batch.side, batch.x, batch.y, batch.spread);
		const bool along = batch.side == BlockSide::North || batch.side == BlockSide::South;
		const Camera &cam = scene.cam;
		faces += batch.count;
		if (batch.count & 1) {
			static const char zeros[sizeof(BlockFace)] = {};
			wrongPairs += std::memcmp(static_cast<const void *>(batch.faces + batch.count), zeros,
			                          sizeof(zeros)) != 0;
		}
		wrongPairs += (reinterpret_cast<std::uintptr_t>(batch.faces) & 15) != 0;
		const float scaleX = Width * 0.5f / cam.tanX, scaleY = Height * 0.5f / cam.tanY;
		for (int i = 0; i < batch.count; i++) {
			const BlockFace &face = batch.faces[i];
			const bool water = batch.side == BlockSide::Water;
			const FaceSize::Extra more = water ? WaterSize::More(face.kind) : FaceSize::More(face.kind);
			const float at[2][3] = {
			  {face.x + c.first[0], face.y + c.first[1], face.z + c.first[2]},
			  {face.x + c.last[0] + more.x, face.y + c.last[1] + more.y, face.z + c.last[2] + more.z}};
			float p[4][3];
			bool bad = false;
			spades::Vector3 seen[4];
			for (int k = 0; k < 4; k++) {
				// as in `CORNERS` of tools/make_vu_program.py
				const int low = k & 1, high = k >> 1;
				const spades::Vector3 v = seen[k] = cam.ToView(spades::MakeVector3(
				  cam.x + at[along ? low : high][0], cam.y + at[along ? 0 : low][1], at[high][2]));
				// nobody but the CPU looks at faces that are not `near`, and it does so for 720p
				if (NeedsClipping(v.x * scaleX, v.y * scaleY * (batch.near ? 1.f : MostLines), v.z)) {
					bad = true;
					continue;
				}
				// the GS knows 16 places in a pixel
				p[k][0] = std::floor((Width * 0.5f + v.x * scaleX / v.z + shiftX) * 16.f) / 16.f;
				p[k][1] = std::floor((Height * 0.5f + v.y * scaleY / v.z + shiftY) * 16.f) / 16.f;
				p[k][2] = WorldDepth / v.z;
			}
			if (bad) {
				// `WorldView::AddNearFaces` only has single blocks
				const bool large = more.x + more.y + more.z > 0;
				if (!batch.near || (large && IsInPicture(cam, seen)))
					missingFaces++;
				continue;
			}
			if (onlyCheck)
				continue;
			const Atmosphere &air = *scene.atmosphere;
			const Atmosphere::Seen *const table = batch.side == BlockSide::Water ? air.water
			                                      : batch.side == BlockSide::Top ? air.ground
			                                                                     : air.sides;
			const float dx = (at[0][0] + at[1][0]) * 0.5f, dy = (at[0][1] + at[1][1]) * 0.5f;
			const uint32_t shown =
			  air.Fog(RGBA(face.r, face.g, face.b, face.glow), table, std::sqrt(dx * dx + dy * dy),
			          batch.side == BlockSide::Water ? scene.waves[face.kind] : 0);
			for (int t = 0; t < 2; t++)
				Rasterize(p[t][0], p[t][1], p[t + 1][0], p[t + 1][1], p[t + 2][0], p[t + 2][1],
				          [&](int x, int y, float a, float b, float d) {
					          const float z = p[t][2] * a + p[t + 1][2] * b + p[t + 2][2] * d;
					          float &old = depth[y * Width + x];
					          if (z > old) {
						          old = z;
						          color[y * Width + x] = shown;
					          }
				          });
		}
	}

	void HostGfx::Picture(const uint32_t *pixels, int lines, const PictureVertex *vertices,
	                      int count) {
		auto texel = [&](int u, int v) {
			u = std::max(0, std::min(PictureWidth - 1, u));
			v = std::max(0, std::min(lines - 1, v));
			return pixels[v * PictureWidth + u];
		};
		for (int i = 0; i + 2 < count; i += 3) {
			const PictureVertex &a = vertices[i], &b = vertices[i + 1], &c = vertices[i + 2];
			Rasterize(a.x, a.y, b.x, b.y, c.x, c.y, [&](int x, int y, float wa, float wb, float wc) {
				const float u = wa * a.u + wb * b.u + wc * c.u - 0.5f;
				const float v = wa * a.v + wb * b.v + wc * c.v - 0.5f;
				const int iu = (int)std::floor(u), iv = (int)std::floor(v);
				const uint32_t c = Mix(Mix(texel(iu, iv), texel(iu + 1, iv), u - iu),
				                       Mix(texel(iu, iv + 1), texel(iu + 1, iv + 1), u - iu), v - iv);
				uint32_t &p = color[y * Width + x];
				p = (Mix(p, c, (c >> 24) / 128.f) & 0xffffffU) | 0x80000000U;
			});
		}
	}

	void HostGfx::Shine(const SolidVertex *vertices, int count) {
		for (int i = 0; i + 2 < count; i += 3) {
			const SolidVertex &a = vertices[i], &b = vertices[i + 1], &c = vertices[i + 2];
			Rasterize(a.x, a.y, b.x, b.y, c.x, c.y, [&](int x, int y, float wa, float wb, float wc) {
				const int at = y * Width + x;
				if (!(this->color[at] >> 24) ||
				    (hidesLight && a.depth * wa + b.depth * wb + c.depth * wc <= depth[at]))
					return;
				uint32_t out = this->color[at] & 0xff000000U;
				for (int k = 0; k < 24; k += 8) {
					const auto part = [k](uint32_t v) { return static_cast<float>((v >> k) & 255U); };
					const float light = part(a.color) * wa + part(b.color) * wb + part(c.color) * wc;
					const float sum = part(this->color[at]) * (1.f + light / 128.f);
					out |= (uint32_t)std::min(sum, 255.f) << k;
				}
				this->color[at] = out;
			});
		}
	}

	float HostGfx::GetSpot(const Spot &spot, int i, int j, bool night) {
		const float dx = (i + 0.5f - spot.x) / spot.radiusX, dy = (j + 0.5f - spot.y) / spot.radiusY;
		const float r = std::sqrt(dx * dx + dy * dy);
		for (int k = 1; k < NumSpotlightRings; k++) {
			const SpotlightRing &a = SpotlightRings[k - 1], &b = SpotlightRings[k];
			if (r < a.radius || r >= b.radius)
				continue;
			const float inside = a.brightness * spot.strength, outside = b.brightness * spot.strength;
			const float part = (r - a.radius) / (b.radius - a.radius);
			return night ? std::sqrt(inside) + (std::sqrt(outside) - std::sqrt(inside)) * part
			             : inside + (outside - inside) * part;
		}
		return 0.f;
	}

	void HostGfx::Darken(const BlockScene &scene, const Spot *spot, const SolidVertex *vertices,
	                     int count, const Solids &bright) {
		const std::vector<uint32_t> day = color;
		std::fill(color.begin(), color.end(), 0U);
		const auto add = [](uint32_t &to, uint32_t what, const float (&light)[3]) {
			uint32_t out = 0;
			for (int k = 0; k < 3; k++) {
				const float part = static_cast<float>(what >> (k * 8) & 255U);
				const float sum = (to >> (k * 8) & 255U) + std::min(part * light[k], 255.f);
				out |= static_cast<uint32_t>(std::min(sum, 255.f)) << (k * 8);
			}
			to = out;
		};
		if (spot) {
			const uint32_t tint =
			  LightAtNight(RGBA(static_cast<uint32_t>(spot->color.x * 128.f),
			                    static_cast<uint32_t>(spot->color.y * 128.f),
			                    static_cast<uint32_t>(spot->color.z * 128.f)));
			for (int j = 0; j < Height; j++)
				for (int i = 0; i < Width; i++) {
					const uint32_t p = day[j * Width + i];
					const float gain = std::min((p >> 24) / 128.f * GetSpot(*spot, i, j, true), 1.99f);
					const float light[3] = {(tint & 255U) / 128.f * gain, (tint >> 8 & 255U) / 128.f * gain,
					                        (tint >> 16 & 255U) / 128.f * gain};
					add(color[j * Width + i], p, light);
				}
		}
		for (int i = 0; i + 2 < count; i += 3) {
			const SolidVertex &a = vertices[i], &b = vertices[i + 1], &c = vertices[i + 2];
			const uint32_t lights[3] = {LightAtNight(a.color), LightAtNight(b.color), LightAtNight(c.color)};
			Rasterize(a.x, a.y, b.x, b.y, c.x, c.y, [&](int x, int y, float wa, float wb, float wc) {
				const int at = y * Width + x;
				if (hidesLight && a.depth * wa + b.depth * wb + c.depth * wc <= depth[at])
					return;
				float light[3];
				for (int k = 0; k < 3; k++) {
					const auto part = [k](uint32_t v) { return static_cast<float>((v >> (k * 8)) & 255U); };
					light[k] = (part(lights[0]) * wa + part(lights[1]) * wb + part(lights[2]) * wc) / 128.f;
				}
				add(color[at], day[at], light);
			});
		}
		adding = true;
		added.assign(color.size(), false);
		Models(scene.cam, bright, 0.f, 0.f);
		Solid(bright.vertices, bright.vertexCount, 0.f, 0.f, false);
		Dots(scene, bright, 0.f, 0.f);
		adding = false;
	}

	void HostGfx::Spotlight(const Spot &spot) {
		const float parts[3] = {spot.color.x, spot.color.y, spot.color.z};
		for (int j = 0; j < Height; j++)
			for (int i = 0; i < Width; i++) {
				uint32_t &p = color[j * Width + i];
				const float gain = std::min((p >> 24) / 128.f * GetSpot(spot, i, j, false), 1.99f);
				uint32_t out = p & 0xff000000U;
				for (int k = 0; k < 3; k++) {
					const float v = (p >> (k * 8)) & 255;
					out |= (uint32_t)std::min(v + v * parts[k] * gain, 255.f) << (k * 8);
				}
				p = out;
			}
	}

	void HostGfx::Held(const Solids &solids) {
		std::fill(depth.begin(), depth.end(), 0.f);
		Models(lastCam, solids, 0.f, 0.f);
		Solid(solids.vertices, solids.vertexCount, 0.f, 0.f, false);
	}

	void HostGfx::Outline(const Solids &solids) {
		const std::vector<uint32_t> behind = color;
		const auto draw = [&](float x, float y) {
			std::fill(depth.begin(), depth.end(), 0.f);
			std::fill(color.begin(), color.end(), 0U);
			Models(lastCam, solids, x, y);
			Solid(solids.vertices, solids.vertexCount, x, y, true);
			// what it has covered
			std::vector<bool> covered(color.size());
			for (std::size_t i = 0; i < color.size(); i++)
				covered[i] = depth[i] > 0.f;
			return covered;
		};
		const std::vector<bool> inside = draw(0.f, 0.f);
		std::vector<uint32_t> picture = behind;
		for (const auto &step : OutlineSteps) {
			const std::vector<bool> beside = draw(step[0], step[1]);
			for (std::size_t i = 0; i < color.size(); i++)
				if (beside[i] && !inside[i])
					picture[i] = color[i] | 0xff000000U;
		}
		color = picture;
	}

	/** As `Model` in tools/make_vu_program.py. */
	void HostGfx::Models(const Camera &cam, const Solids &solids, float shiftX, float shiftY) {
		const float scaleX = Width * 0.5f / cam.tanX, scaleY = Height * 0.5f / cam.tanY;
		for (int n = 0; n < solids.batchCount; n++) {
			const ModelBatch &batch = solids.batches[n];
			const ModelPlace &place = solids.places[batch.place];
			wrongPairs += (batch.count & 3) || (reinterpret_cast<std::uintptr_t>(batch.faces) & 15);
			modelFaces += batch.count;
			shadowFaces += batch.alpha < 0x80 ? batch.count : 0;
			spades::Vector3 axes[3] = {place.axes[0], place.axes[1], place.axes[2]};
			if (batch.axis == 1)
				std::swap(axes[0], axes[1]);
			const float spreadX = batch.axis == 2 ? batch.spread : 0.f,
			            spreadZ = batch.axis == 2 ? 0.f : batch.spread;
			for (int i = 0; i < batch.count; i++) {
				const ModelFace &face = batch.faces[i];
				const float at[2][3] = {{face.first[0] - spreadX, face.first[1] - batch.spread,
				                         face.first[2] - spreadZ},
				                        {face.last[0] + spreadX, face.last[1] + batch.spread,
				                         face.last[2] + spreadZ}};
				SolidVertex corners[4];
				const uint8_t rgb[3] = {face.r, face.g, face.b};
				uint32_t shown = static_cast<uint32_t>(batch.alpha) << 24;
				for (int k = 0; k < 3; k++) {
					const float v = rgb[k] * batch.light[k] + face.custom * batch.custom[k] + batch.fog[k];
					wrongModels += v < 0.f || v >= 256.f;
					shown |= (static_cast<uint32_t>(v) & 255U) << (k * 8);
				}
				for (int k = 0; k < 4; k++) {
					const int low = k & 1, high = k >> 1;
					const spades::Vector3 v = place.origin + axes[0] * at[high][0] +
					                          axes[1] * at[low][1] + axes[2] * at[high][2];
					const float x = v.x * scaleX, y = v.y * scaleY;
					wrongModels += v.z < place.depth || std::fabs(x) > GuardBand * v.z * 1.02f ||
					               std::fabs(y) * MostLines > GuardBand * v.z * 1.02f;
					corners[k] = {Width * 0.5f + x / v.z, Height * 0.5f + y / v.z, place.depth / v.z,
					              shown};
				}
				const SolidVertex two[6] = {corners[0], corners[1], corners[2],
				                            corners[1], corners[2], corners[3]};
				Solid(two, 6, shiftX, shiftY, ownAlpha);
			}
		}
	}

	/** Reads what the GS gets: for each strip a head, and then a colour and a place for each corner. */
	void HostGfx::Water(const BlockScene &scene, float shiftX, float shiftY) {
		waterCorners = 0;
		if (!scene.water)
			return;
		alignas(16) static uint64_t words[32768];
		constexpr float Corner = 1000.f, MostDepth = 65535.f;
		const WaterView view(*scene.water, scene.cam, *scene.atmosphere, Width, Height, Corner,
		                     WorldDepth * MostDepth);
		const uint64_t *const end = view.Draw(WaterView::Head(), words, words + 32768);
		for (const uint64_t *w = words; w < end;) {
			const int count = static_cast<int>(w[4]);
			w += 6;
			SolidVertex corners[3];
			for (int i = 0; i < count; i++, w += 2) {
				corners[0] = corners[1];
				corners[1] = corners[2];
				corners[2] = {(w[1] & 0xffff) / 16.f - Corner, ((w[1] >> 16) & 0xffff) / 16.f - Corner,
				              (w[1] >> 32) / MostDepth, static_cast<uint32_t>(w[0])};
				if (i >= 2)
					Solid(corners, 3, shiftX, shiftY, false);
			}
			waterCorners += count;
		}
	}

	/** A colour, two places, another colour, and the last place of each triangle. */
	void HostGfx::Blades(const BlockScene &scene, float shiftX, float shiftY) {
		blades = 0;
		if (!scene.grass)
			return;
		enum { Most = 4096, Words = GrassView::Words };
		static uint64_t words[Most * Words];
		constexpr float Corner = 1000.f, MostDepth = 65535.f;
		const GrassView view(scene.cam, *scene.atmosphere, Width, Height, Corner,
		                     WorldDepth * MostDepth);
		blades = view.Draw(*scene.grass, words, Most);
		for (const uint64_t *w = words; w != words + blades * Words; w += Words) {
			const auto corner = [&](uint64_t place, uint64_t shown) {
				return SolidVertex{(place & 0xffff) / 16.f - Corner,
				                   ((place >> 16) & 0xffff) / 16.f - Corner, (place >> 32) / MostDepth,
				                   static_cast<uint32_t>(shown)};
			};
			const SolidVertex corners[3] = {corner(w[1], w[0]), corner(w[2], w[0]), corner(w[4], w[3])};
			const std::vector<float> before = scene.atmosphere->IsNight() ? depth : std::vector<float>();
			Solid(corners, 3, shiftX, shiftY, false, true);
			if (!before.empty())
				depth = before;
		}
	}

	/** The same for sprites. */
	void HostGfx::Dots(const BlockScene &scene, const Solids &solids, float shiftX, float shiftY) {
		std::vector<uint64_t> words(solids.dotCount * 4);
		constexpr float Corner = 1000.f, MostDepth = 65535.f;
		const DotView view(scene.cam, *scene.atmosphere, Width, Height, Corner, WorldDepth * MostDepth,
		                   MostDepth);
		dots = view.Draw(solids.dots, solids.dotCount, words.data());
		for (int i = 0; i < dots; i++) {
			const uint64_t *const w = &words[i * 4];
			auto at = [&](uint64_t v, int shift) {
				return ((v >> shift) & 0xffff) / 16.f - Corner + (shift ? shiftY : shiftX);
			};
			const float z = (w[3] >> 32) / MostDepth;
			const uint32_t shown = static_cast<uint32_t>(w[0]);
			for (int y = std::max(0, (int)std::ceil(at(w[2], 16) - 0.5f)); y < Height && y + 0.5f < at(w[3], 16); y++)
				for (int x = std::max(0, (int)std::ceil(at(w[2], 0) - 0.5f)); x < Width && x + 0.5f < at(w[3], 0); x++) {
					if (adding) {
						Add(x, y, z, shown);
						continue;
					}
					float &d = depth[y * Width + x];
					if (z < d)
						continue;
					d = z;
					uint32_t &p = color[y * Width + x];
					const uint32_t glow = p & 0xff000000U;
					Blend(x, y, shown, false);
					p = (p & 0xffffffU) | glow;
				}
		}
	}

	/** Does what the GS does: a list of registers, for each brick a fan. */
	void HostGfx::Bricks(const BlockScene &scene, const Solids &solids, float shiftX, float shiftY) {
		std::vector<uint64_t> words(solids.brickCount * BrickView::Words);
		constexpr float Corner = 1000.f, MostDepth = 65535.f;
		const BrickView view(scene.cam, *scene.atmosphere, Width, Height, Corner,
		                     WorldDepth * MostDepth, MostDepth);
		bricks = view.Draw(solids.bricks, solids.brickCount, 0, words.data());
		std::vector<SolidVertex> triangles;
		for (int i = 0; i < bricks; i++) {
			SolidVertex first = {}, last = {};
			uint32_t shown = 0;
			int corners = 0;
			for (int k = 0; k < BrickView::Words; k++) {
				const uint64_t w = words[i * BrickView::Words + k];
				if (k == 1 || k == 6 || k == 9)
					shown = static_cast<uint32_t>(w);
				if (k == 0 || k == 1 || k == 6 || k == 9)
					continue;
				const SolidVertex corner = {(w & 0xffff) / 16.f - Corner,
				                            ((w >> 16) & 0xffff) / 16.f - Corner,
				                            (w >> 32) / MostDepth, shown};
				if (corners == 0)
					first = corner;
				if (corners++ >= 2) {
					triangles.push_back(first);
					triangles.push_back(last);
					triangles.push_back(corner);
				}
				last = corner;
			}
		}
		Solid(triangles.data(), static_cast<int>(triangles.size()), shiftX, shiftY, false);
	}

	void HostGfx::Solid(const SolidVertex *vertices, int count, float shiftX, float shiftY,
	                    bool replace, bool smooth) {
		for (int i = 0; i + 2 < count; i += 3) {
			const SolidVertex &a = vertices[i], &b = vertices[i + 1], &c = vertices[i + 2];
			Rasterize(a.x + shiftX, a.y + shiftY, b.x + shiftX, b.y + shiftY, c.x + shiftX,
			          c.y + shiftY, [&](int x, int y, float wa, float wb, float wc) {
				          const float z = wa * a.depth + wb * b.depth + wc * c.depth;
				          if (adding) {
					          Add(x, y, z, c.color);
					          return;
				          }
				          float &d = depth[y * Width + x];
				          if (z < d)
					          return;
				          d = z;
				          uint32_t &p = color[y * Width + x];
				          const uint32_t glow = p & 0xff000000U;
				          if (replace) {
					          p = c.color;
					          return;
				          }
				          uint32_t shown = c.color;
				          if (smooth) {
					          shown = 0;
					          for (int k = 0; k < 32; k += 8) {
						          const auto part = [k](uint32_t v) { return static_cast<float>((v >> k) & 255U); };
						          shown |= static_cast<uint32_t>(part(a.color) * wa + part(b.color) * wb +
						                                         part(c.color) * wc)
						                   << k;
					          }
				          }
				          Blend(x, y, shown, false);
				          p = (p & 0xffffffU) | glow;
			          });
		}
	}

	void HostGfx::Rect(float x, float y, float w, float h, uint32_t c) {
		const int left = (int)std::lround(Squeezed(x)), right = (int)std::lround(Squeezed(x + w));
		for (int j = (int)std::lround(y); j < (int)std::lround(y + h); j++)
			for (int i = left; i < right; i++)
				Blend(i, j, c, false);
	}

	void HostGfx::Image(float x, float y, float w, float h, float u, float v, float uw, float vh,
	                    uint32_t c) {
		const float xy[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
		ImageQuad(xy, u, v, uw, vh, c, false);
	}

	void HostGfx::ImageQuad(const float (&xy)[8], float u, float v, float uw, float vh,
	                        uint32_t tint, bool additive) {
		if (sheet.empty())
			return;
		auto texel = [&](int s, int t) {
			s = std::max(0, std::min(sheetWidth - 1, s));
			t = std::max(0, std::min(sheetHeight - 1, t));
			return sheet[t * sheetWidth + s];
		};
		static const int corners[2][3] = {{0, 1, 2}, {3, 2, 1}};
		for (const auto &t : corners) {
			auto cu = [&](int k) { return u + ((k & 1) ? uw : 0.f); };
			auto cv = [&](int k) { return v + ((k & 2) ? vh : 0.f); };
			Rasterize(Squeezed(xy[t[0] * 2]), xy[t[0] * 2 + 1], Squeezed(xy[t[1] * 2]),
			          xy[t[1] * 2 + 1], Squeezed(xy[t[2] * 2]), xy[t[2] * 2 + 1],
			          [&](int x, int y, float a, float b, float c) {
				          const float s = a * cu(t[0]) + b * cu(t[1]) + c * cu(t[2]) - 0.5f;
				          const float r = a * cv(t[0]) + b * cv(t[1]) + c * cv(t[2]) - 0.5f;
				          const int is = (int)std::floor(s), ir = (int)std::floor(r);
				          const uint32_t p =
				            Mix(Mix(texel(is, ir), texel(is + 1, ir), s - is),
				                Mix(texel(is, ir + 1), texel(is + 1, ir + 1), s - is), r - ir);
				          Blend(x, y, Modulate(p, tint), additive);
			          });
		}
	}

	void HostGfx::Glow(float strength) {
		// the same steps as in `Ps2Gfx::Glow`
		struct Level {
			int width, height;
			std::vector<uint32_t> pixels;
		};
		std::vector<Level> levels;
		auto texel = [](const Level &l, int x, int y) {
			return l.pixels[std::max(0, std::min(l.height - 1, y)) * l.width +
			                std::max(0, std::min(l.width - 1, x))];
		};
		auto sample = [&](const Level &l, float x, float y) {
			x -= 0.5f;
			y -= 0.5f;
			const int ix = (int)std::floor(x), iy = (int)std::floor(y);
			return Mix(Mix(texel(l, ix, iy), texel(l, ix + 1, iy), x - ix),
			           Mix(texel(l, ix, iy + 1), texel(l, ix + 1, iy + 1), x - ix), y - iy);
		};
		Level full{Width, Height, color};
		for (const Level *from = &full; levels.size() < 5;) {
			Level half{from->width / 2, from->height / 2, {}};
			for (int y = 0; y < half.height; y++)
				for (int x = 0; x < half.width; x++)
					half.pixels.push_back(sample(*from, x * 2 + 1.f, y * 2 + 1.f));
			levels.push_back(std::move(half));
			from = &levels.back();
		}
		for (int i = 3; i >= 1; i--) {
			const float part = std::sqrt((4.f - i) / (5.f - i));
			for (int y = 0; y < levels[i].height; y++)
				for (int x = 0; x < levels[i].width; x++) {
					uint32_t &p = levels[i].pixels[y * levels[i].width + x];
					p = Mix(p, sample(levels[i + 1], x * 0.5f + 0.25f, y * 0.5f + 0.25f), part);
				}
		}
		for (int y = 0; y < Height; y++)
			for (int x = 0; x < Width; x++) {
				uint32_t &p = color[y * Width + x];
				p = Mix(p, sample(levels[1], x * 0.25f + 0.125f, y * 0.25f + 0.125f), strength);
			}
	}

	void HostGfx::Trail(float strength) {
		for (std::size_t i = 0; i < color.size(); i++)
			color[i] = Mix(color[i], previous[i], strength);
	}

	void HostGfx::Minimap(const uint16_t *pixels, bool, float firstU, float firstV, float size,
	                      float x, float y) {
		constexpr int Mask = MinimapSize - 1;
		const int left = (int)std::lround(Squeezed(x));
		const int width = (int)std::lround(MinimapSize * squeeze);
		for (int j = 0; j < MinimapSize; j++)
			for (int i = 0; i < width; i++) {
				const int u = (int)std::floor(firstU + (i + 0.5f) * size / width),
				          v = (int)std::floor(firstV + (j + 0.5f) * size / MinimapSize);
				const uint32_t p = pixels[(v & Mask) * MinimapSize + (u & Mask)];
				Blend(left + i, (int)y + j,
				      RGBA((p & 31) << 3, ((p >> 5) & 31) << 3, ((p >> 10) & 31) << 3), false);
			}
	}

	bool HostGfx::Save(const std::string &path) const {
		FILE *f = std::fopen(path.c_str(), "wb");
		if (!f)
			return false;
		std::fprintf(f, "P6\n%d %d\n255\n", (int)Width, (int)Height);
		for (uint32_t p : color) {
			const unsigned char rgb[3] = {(unsigned char)p, (unsigned char)(p >> 8),
			                              (unsigned char)(p >> 16)};
			std::fwrite(rgb, 1, 3, f);
		}
		std::fclose(f);
		return true;
	}
} // namespace ps2
