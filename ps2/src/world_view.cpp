// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "world_view.h"

#include <cmath>
#include <cstdlib>
#include <malloc.h>
#include <new>

#include "clip.h"

using spades::IntVector3;
using spades::client::GameMap;

namespace ps2 {
	namespace {
		constexpr float Pi = 3.14159265f;
		/** Stands in for "straight up/down", where the slope would be infinite. */
		constexpr float Steep = 1.e+6f;
		constexpr float NearClip = 0.01f;

		/**
		 * Position on the unrolled cylinder of a ray that falls `slope` blocks per
		 * block of horizontal distance: the side is -1..1, the lid -2..-1 and the
		 * bottom 1..2. Blocks stay straight on each part and rows are spread about
		 * evenly over the picture.
		 */
		inline float Unroll(float slope) {
			if (slope > 1.f)
				return 2.f - 1.f / slope;
			if (slope < -1.f)
				return -2.f - 1.f / slope;
			return slope;
		}
		inline float SlopeAt(float s) {
			if (s > 1.f)
				return s < 1.99999f ? 1.f / (2.f - s) : Steep;
			if (s < -1.f)
				return s > -1.99999f ? -1.f / (2.f + s) : -Steep;
			return s;
		}

		/**
		 * The EE has no count-trailing-zeros instruction and `__builtin_ctz` calls
		 * into libgcc. The exponent of the lowest set bit as a float does it inline.
		 * `v` must not be zero.
		 */
		inline int CountTrailingZeros(uint64_t v) {
			uint32_t word = static_cast<uint32_t>(v);
			int base = 0;
			if (!word) {
				word = static_cast<uint32_t>(v >> 32);
				base = 32;
			}
			union {
				float f;
				uint32_t u;
			} lowest;
			lowest.f = static_cast<float>(static_cast<int32_t>(word & (0U - word)));
			return base + static_cast<int>((lowest.u >> 23) & 0xff) - 127;
		}

		/** Everything that stays the same for all lines of a frame. */
		struct FrameInfo {
			const GameMap *map;
			const uint32_t *cells;
			float x, y, z;
			int startX, startY;
			float rowScale, rowOffset;
			float topDz;
			/** Bit z is set if the bottom of a block at z is above the eye. */
			uint64_t aboveEye;
			uint32_t fogRedBlue, fogGreen, sky, water;
			float fogDistance, fogPerBlock;
			/** Height of each z above (-) or below (+) the eye, and its inverse. */
			float dz[65], invDz[65];
			/** Slope of the ray through the middle of each row. */
			float slope[WorldView::Rows];

			/** `shade` is in quarters (4 = full), `t` the horizontal distance. */
			inline uint32_t Shade(uint32_t color, int shade, float t) const {
				// linear fog, as in SWRenderer::ApplyFog
				int fog = static_cast<int>(t * fogPerBlock);
				if (fog > 256)
					fog = 256;
				const uint32_t keep = static_cast<uint32_t>((256 - fog) * shade) >> 2;
				const uint32_t rb = (color & 0x00ff00ffU) * keep + fogRedBlue * fog;
				const uint32_t g = (color & 0x0000ff00U) * keep + fogGreen * fog;
				return 0x80000000U | ((rb >> 8) & 0x00ff00ffU) | ((g >> 8) & 0x0000ff00U);
			}

			/** Row where the ray towards height `z` at distance `t` falls. */
			inline float Row(int z_, float t, float invT) const {
				float s = dz[z_] * invT;
				if (s > 1.f)
					s = 2.f - t * invDz[z_];
				else if (s < -1.f)
					s = -2.f - t * invDz[z_];
				return s * rowScale + rowOffset;
			}
		};

		inline float Inverse(float t) { return 1.f / (t > NearClip ? t : NearClip); }

		/** A row is covered by an edge if the edge is above its centre. */
		inline int Edge(float row) {
			return row > 0.f ? static_cast<int>(row + 0.5f) : 0;
		}

		inline void Fill(uint32_t *p, int from, int to, uint32_t color) {
			for (uint32_t *q = p + from, *end = p + to; q < end; q++)
				*q = color;
		}

		/** Draws one line, front to back. */
		class LineRenderer {
			/** A run of rows that nothing has been drawn on yet. */
			struct Span {
				int lo, hi;
			};
			enum { MaxSpans = 24 };

			const FrameInfo &f;
			uint32_t *const pixels;
			/** Top to bottom. There is one, unless something hangs in the air. */
			Span spans[MaxSpans];
			int count;

			/** Draws on the free rows from `from` to `to`. */
			template <class ColorFn> void Cover(int from, int to, ColorFn color) {
				bool known = false;
				uint32_t c = 0;
				for (int i = count - 1; i >= 0; i--) {
					Span &span = spans[i];
					if (span.hi <= from)
						return;
					if (span.lo >= to)
						continue;
					const int a = from > span.lo ? from : span.lo;
					const int b = to < span.hi ? to : span.hi;
					if (a >= b)
						continue;
					if (!known) {
						c = color();
						known = true;
					}
					Fill(pixels, a, b, c);

					if (a > span.lo && b < span.hi) {
						if (count == MaxSpans) {
							// no room to remember both parts: close the lower one
							Fill(pixels, b, span.hi, c);
							span.hi = a;
							continue;
						}
						for (int j = count++; j > i + 1; j--)
							spans[j] = spans[j - 1];
						spans[i + 1] = {b, span.hi};
						span.hi = a;
					} else if (a > span.lo) {
						span.hi = a;
					} else if (b < span.hi) {
						span.lo = b;
					} else {
						count--;
						for (int j = i; j < count; j++)
							spans[j] = spans[j + 1];
					}
				}
			}

			/** A column with gaps, or next to one: draw each visible face. */
			void DrawComplex(int mx, int my, uint64_t previous, float t0, float t1, float inv0,
			                 float inv1, int sideShade) {
				const GameMap &map = *f.map;
				const uint64_t solid = map.GetSolidMapWrapped(mx, my);
				auto color = [&](int z) { return SurfaceMap::ShownColor(map.GetColor(mx, my, z)); };
				if (!solid)
					return;

				// side faces first (nearest), only where the neighbour is open
				for (uint64_t open = solid & ~previous; open && count; open &= open - 1) {
					const int z = CountTrailingZeros(open);
					const int from = Edge(f.Row(z, t0, inv0));
					if (from >= spans[count - 1].hi)
						break;
					Cover(from, Edge(f.Row(z + 1, t0, inv0)),
					      [&] { return f.Shade(color(z), sideShade, t0); });
				}

				const float middle = (t0 + t1) * 0.5f;
				// top faces below the eye, highest first
				for (uint64_t tops = solid & ~(solid << 1); tops; tops &= tops - 1) {
					const int z = CountTrailingZeros(tops);
					if (f.dz[z] > 0.f)
						Cover(Edge(f.Row(z, t1, inv1)), Edge(f.Row(z, t0, inv0)),
						      [&] { return f.Shade(color(z), 4, middle); });
				}

				// ceilings above the eye, lowest first
				uint64_t bottoms = solid & ~(solid >> 1) & f.aboveEye;
				if (bottoms) {
					int found[32], n = 0;
					for (; bottoms; bottoms &= bottoms - 1)
						found[n++] = CountTrailingZeros(bottoms);
					while (n--) {
						const int z = found[n];
						Cover(Edge(f.Row(z + 1, t0, inv0)), Edge(f.Row(z + 1, t1, inv1)),
						      [&] { return f.Shade(color(z), 2, middle); });
					}
				}
			}

			/** Beyond the edge of the map there is only water. */
			void DrawOpenWater() {
				const float depth = f.dz[63];
				if (depth <= 0.f)
					return;
				for (; count; count--) {
					Span &span = spans[count - 1];
					for (; span.hi > span.lo; span.hi--) {
						const float slope = f.slope[span.hi - 1];
						if (slope * f.fogDistance <= depth)
							return;
						const float t = depth / slope;
						pixels[span.hi - 1] = f.Shade(f.water, 4, t);
					}
				}
			}

		public:
			LineRenderer(const FrameInfo &f, uint32_t *pixels, int lo, int hi)
			    : f(f), pixels(pixels), count(1) {
				spans[0] = {lo, hi};
			}

			void Draw(float dirX, float dirY) {
				if (fabsf(dirX) < 1.e-5f)
					dirX = 1.e-5f;
				if (fabsf(dirY) < 1.e-5f)
					dirY = 1.e-5f;
				const uint32_t *const cells = f.cells;
				const float *const heights = f.dz;
				const bool east = dirX > 0.f, south = dirY > 0.f;
				const float deltaX = fabsf(1.f / dirX), deltaY = fabsf(1.f / dirY);
				float nextX = (east ? (f.startX + 1 - f.x) : (f.x - f.startX)) * deltaX;
				float nextY = (south ? (f.startY + 1 - f.y) : (f.y - f.startY)) * deltaY;

				// Cell indices interleave the bits of x and y; adding with the other
				// coordinate's bits set makes the carry skip over them.
				uint32_t ix = SurfaceMap::IndexX(f.startX), iy = SurfaceMap::IndexY(f.startY);
				const uint32_t stepX = east ? ~SurfaceMap::MaskX + 4U : 0U - 4U;
				const uint32_t stepY = south ? ~SurfaceMap::MaskY + 1U : 0U - 1U;

				// The lowest run of free rows. Most columns only touch this one, so
				// it is kept out of `spans` while walking.
				int lo = spans[0].lo, hi = spans[0].hi;

				// where to stop: the fog, or the edge of the map
				const float exitX = (east ? 512.f - f.x : f.x) * deltaX;
				const float exitY = (south ? 512.f - f.y : f.y) * deltaY;
				const float exit = exitX < exitY ? exitX : exitY;
				float end = exit < f.fogDistance ? exit : f.fogDistance;
				// ... or when even the lowest ground is above the rows we need
				if (f.slope[lo] > 0.f && end * f.slope[lo] > f.dz[63])
					end = f.dz[63] / f.slope[lo];

				// A column is in view if its top is above this slope.
				float slopeHi = f.slope[hi - 1];
				// Looking up, everything past the highest hill is sky.
				if (slopeHi < 0.f && end * slopeHi < f.topDz)
					end = f.topDz / slopeHi;
				float t0 = 0.f;
				uint32_t previous = 0; // the first column has no visible sides
				bool steppedX = false;

				while (t0 < end) {
					const uint32_t cell = cells[ix + iy];
					const int top = SurfaceMap::Top(cell);
					const float dz = heights[top];
					const float t1 = nextX < nextY ? nextX : nextY;

					if (dz < slopeHi * (dz < 0.f ? t0 : t1)) {
						const int neighbour = SurfaceMap::Top(previous);
						if (!((cell | previous) & SurfaceMap::Complex)) {
							// Solid all the way down, like the column before it: it hides
							// everything from its top downwards.
							int side = hi;
							if (top < neighbour) {
								const float inv0 = Inverse(t0);
								side = Edge(f.Row(top, t0, inv0));
								if (side < lo)
									side = lo;
								uint32_t color = cell & SurfaceMap::ColorMask;
								int from = side;
								for (int z = top; from < hi; z++) {
									int to = hi;
									if (z + 1 < neighbour) {
										to = Edge(f.Row(z + 1, t0, inv0));
										if (to > hi)
											to = hi;
									}
									if (from < to) {
										if (z > top)
											color = SurfaceMap::ShownColor(
											  f.map->GetColor(SurfaceMap::XOf(ix),
											                  SurfaceMap::YOf(iy), z));
										Fill(pixels, from, to,
										     f.Shade(color, (steppedX || !south) ? 3 : 4, t0));
										from = to;
									}
								}
								if (side < hi)
									hi = side;
							}
							if (dz > 0.f) {
								int far = Edge(f.Row(top, t1, Inverse(t1)));
								if (far < lo)
									far = lo;
								if (far < hi) {
									Fill(pixels, far, hi,
									     f.Shade(cell & SurfaceMap::ColorMask, 4,
									             (t0 + t1) * 0.5f));
									hi = far;
								}
							}
							if (hi <= lo) {
								if (--count == 0)
									return;
								lo = spans[count - 1].lo;
								hi = spans[count - 1].hi;
							}
						} else {
							const int mx = SurfaceMap::XOf(ix), my = SurfaceMap::YOf(iy);
							uint64_t before = ~0ULL;
							if (t0 > 0.f)
								before = steppedX
								           ? f.map->GetSolidMapWrapped(mx + (east ? -1 : 1), my)
								           : f.map->GetSolidMapWrapped(mx, my + (south ? -1 : 1));
							spans[count - 1].hi = hi;
							DrawComplex(mx, my, before, t0, t1, Inverse(t0), Inverse(t1),
							            (steppedX || !south) ? 3 : 4);
							if (!count)
								return;
							lo = spans[count - 1].lo;
							hi = spans[count - 1].hi;
						}
						slopeHi = f.slope[hi - 1];
						// even the highest hill is below the free rows from here on
						if (slopeHi < 0.f && end * slopeHi < f.topDz)
							end = f.topDz / slopeHi;
					}

					previous = cell;
					if (nextX < nextY) {
						ix = (ix + stepX) & SurfaceMap::MaskX;
						t0 = nextX;
						nextX += deltaX;
						steppedX = true;
					} else {
						iy = (iy + stepY) & SurfaceMap::MaskY;
						t0 = nextY;
						nextY += deltaY;
						steppedX = false;
					}
				}

				spans[count - 1].hi = hi;
				if (t0 >= exit)
					DrawOpenWater();
				for (int i = 0; i < count; i++)
					Fill(pixels, spans[i].lo, spans[i].hi, f.sky);
			}
		};
	} // namespace

	WorldView::WorldView() {
		pixels =
		  static_cast<uint32_t *>(memalign(128, 2 * MaxLines * Rows * sizeof(uint32_t)));
		if (!pixels)
			throw std::bad_alloc();
		buffers[0] = pixels;
		buffers[1] = pixels + MaxLines * Rows;
		mesh.reserve(4096);
	}
	WorldView::~WorldView() { std::free(buffers[0]); }

	uint32_t *WorldView::NextBuffer() {
		pixels = pixels == buffers[0] ? buffers[1] : buffers[0];
		return pixels;
	}

	void WorldView::ChooseLines(const Camera &cam, int detail) {
		// a few pixels more than the picture, for texture filtering
		const float tanX = cam.tanX * (1.f + 4.f / (ViewW * 0.5f));
		const float tanY = cam.tanY * (1.f + 4.f / (ViewH * 0.5f));
		const float cp = cam.cosPitch, sp = cam.sinPitch;

		// how far the picture reaches to each side of the view direction
		const float nearest = cp - tanY * fabsf(sp);
		const float reach = nearest > 0.001f ? atan2f(tanX, nearest) : Pi;

		int turns = static_cast<int>(detail * Pi / atanf(cam.tanX)) / SegmentLines;
		const int most = nearest > 0.001f
		                   ? static_cast<int>((MaxLines / SegmentLines - 2) * Pi / reach)
		                   : MaxLines / SegmentLines;
		if (turns > most)
			turns = most;
		linesPerTurn = turns * SegmentLines;
		const float segmentAngle = 2.f * Pi / turns;
		int first = static_cast<int>(floorf((cam.yaw - reach) / segmentAngle));
		int last = static_cast<int>(floorf((cam.yaw + reach) / segmentAngle));
		if (last - first >= turns)
			last = first + turns - 1;
		firstLine = first * SegmentLines;
		numLines = (last - first + 1) * SegmentLines;

		// The part of each line that is inside the picture: four planes through
		// the eye, each linear in the slope of the ray.
		const float step = 2.f * Pi / linesPerTurn;
		float angle = (firstLine + 0.5f) * step - cam.yaw;
		float c = cosf(angle), s = sinf(angle);
		const float stepCos = cosf(step), stepSin = sinf(step);
		float lowest = 2.f, highest = -2.f;
		for (int i = 0; i < numLines; i++) {
			float lo = -Steep, hi = Steep;
			auto limit = [&](float a, float b) {
				if (b > 1.e-6f) {
					const float v = -a / b;
					if (v > lo)
						lo = v;
				} else if (b < -1.e-6f) {
					const float v = -a / b;
					if (v < hi)
						hi = v;
				} else if (a < 0.f) {
					hi = -Steep;
				}
			};
			limit(c * cp * tanX - fabsf(s), sp * tanX);
			limit(c * cp * tanY + c * sp, sp * tanY - cp);
			limit(c * cp * tanY - c * sp, sp * tanY + cp);

			LineRange &range = ranges[i];
			if (lo < hi) {
				range.lo = Unroll(lo);
				range.hi = Unroll(hi);
				if (range.lo < lowest)
					lowest = range.lo;
				if (range.hi > highest)
					highest = range.hi;
			} else {
				range.lo = range.hi = 0.f;
			}

			const float turned = c * stepCos - s * stepSin;
			s = s * stepCos + c * stepSin;
			c = turned;
		}

		rowScale = (Rows - 4) / (highest - lowest);
		const float level = (Rows - 4) / (2.f * tanY);
		if (rowScale > level)
			rowScale = level;
		rowBase = lowest - 2.f / rowScale;
	}

	void WorldView::Render(const GameMap &map, const SurfaceMap &surface, const Camera &cam,
	                       IntVector3 fogColor, float fogDistance, int detail) {
		NextBuffer();
		ChooseLines(cam, detail);

		FrameInfo f;
		f.map = &map;
		f.cells = surface.Cells();
		f.x = cam.x;
		f.y = cam.y;
		f.z = cam.z;
		f.startX = static_cast<int>(floorf(cam.x));
		f.startY = static_cast<int>(floorf(cam.y));
		f.rowScale = rowScale;
		f.rowOffset = -rowBase * rowScale;
		for (int r = 0; r < Rows; r++)
			f.slope[r] = SlopeAt((r + 0.5f) / rowScale + rowBase);
		f.fogDistance = fogDistance;
		f.fogPerBlock = 256.f / fogDistance;
		f.aboveEye = 0;
		for (int z = 0; z < 63 && z + 1 < cam.z; z++)
			f.aboveEye |= 1ULL << z;
		f.fogRedBlue = static_cast<uint32_t>(fogColor.x) | (static_cast<uint32_t>(fogColor.z) << 16);
		f.fogGreen = static_cast<uint32_t>(fogColor.y) << 8;
		f.sky = 0x80000000U | f.fogRedBlue | f.fogGreen;
		f.water = surface.WaterColor();
		for (int z = 0; z <= 64; z++) {
			float dz = z - cam.z;
			if (fabsf(dz) < 0.001f)
				dz = 0.001f;
			f.dz[z] = dz;
			f.invDz[z] = 1.f / dz;
		}
		f.topDz = f.dz[surface.HighestZ()];

		const float step = 2.f * Pi / linesPerTurn;
		const float start = (firstLine + 0.5f) * step;
		float c = cosf(start), s = sinf(start);
		const float stepCos = cosf(step), stepSin = sinf(step);
		for (int i = 0; i < numLines; i++) {
			const LineRange &range = ranges[i];
			if (range.lo < range.hi) {
				int lo = static_cast<int>((range.lo - rowBase) * rowScale) - 1;
				int hi = static_cast<int>((range.hi - rowBase) * rowScale) + 2;
				if (lo < 0)
					lo = 0;
				if (hi > Rows)
					hi = Rows;
				LineRenderer(f, pixels + i * Rows, lo, hi).Draw(c, s);
			}
			const float turned = c * stepCos - s * stepSin;
			s = s * stepCos + c * stepSin;
			c = turned;
		}

		BuildMesh(cam);
	}

	void WorldView::BuildMesh(const Camera &cam) {
		mesh.clear();

		// Rings of the mesh. The lid and the bottom need several, because lines
		// run together towards their centre.
		static const float rings[] = {-2.f,  -1.85f, -1.65f, -1.4f, -1.2f, -1.f,
		                              1.f,   1.2f,   1.4f,   1.65f, 1.85f, 2.f};
		float s[16];
		int numRings = 0;
		const float top = rowBase, bottom = rowBase + Rows / rowScale;
		s[numRings++] = top > -2.f ? top : -2.f;
		for (float ring : rings)
			if (ring > s[0] + 0.001f && ring < bottom - 0.001f)
				s[numRings++] = ring;
		if (bottom < 2.f)
			s[numRings++] = bottom;

		const ViewClipper clipper(cam, 0.02f);
		const float scaleX = ViewW * 0.5f / cam.tanX, scaleY = ViewH * 0.5f / cam.tanY;

		Corner columns[2][16];
		const float segmentAngle = 2.f * Pi * SegmentLines / linesPerTurn;
		const int segments = numLines / SegmentLines;
		for (int i = 0; i <= segments; i++) {
			const float angle = (firstLine / SegmentLines + i) * segmentAngle - cam.yaw;
			const float ca = cosf(angle), sa = sinf(angle);
			Corner *column = columns[i & 1];
			for (int j = 0; j < numRings; j++) {
				float radius = 1.f, z = s[j];
				if (z > 1.f) {
					radius = 2.f - z;
					z = 1.f;
				} else if (z < -1.f) {
					radius = 2.f + z;
					z = -1.f;
				}
				Corner &c = column[j];
				const float ahead = radius * ca;
				c.right = radius * sa;
				c.down = z * cam.cosPitch - ahead * cam.sinPitch;
				c.ahead = ahead * cam.cosPitch + z * cam.sinPitch;
				c.u = (s[j] - rowBase) * rowScale;
				c.v = static_cast<float>(i * SegmentLines);
			}
			if (i == 0)
				continue;

			const Corner *left = columns[(i - 1) & 1];
			for (int j = 0; j + 1 < numRings; j++) {
				Corner polygon[MaxClipped] = {left[j], column[j], column[j + 1], left[j + 1]};
				const int n = clipper.Clip(polygon, 4);
				if (n < 3)
					continue;

				WorldVertex projected[MaxClipped];
				for (int k = 0; k < n; k++) {
					const Corner &c = polygon[k];
					const float q = 1.f / c.ahead;
					projected[k] = {ViewW * 0.5f + c.right * q * scaleX,
					                ViewH * 0.5f + c.down * q * scaleY, q, c.u, c.v};
				}
				for (int k = 2; k < n; k++) {
					mesh.push_back(projected[0]);
					mesh.push_back(projected[k - 1]);
					mesh.push_back(projected[k]);
				}
			}
		}
	}

	void WorldView::Draw(Gfx &gfx) const {
		gfx.World(pixels, numLines, mesh.data(), static_cast<int>(mesh.size()));
	}
} // namespace ps2
