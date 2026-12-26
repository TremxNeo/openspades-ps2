// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.

#include "block_mesh.h"
#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <new>

using spades::client::GameMap;

namespace ps2 {
	namespace {
		/** Two waves cross each other: one has 8 steps, and the other one 4. */
		inline uint8_t WaveOf(int x, int y) {
			const int a = ((x + 2 * y) >> 1) & 7, b = ((5 * x - 3 * y) >> 2) & 3;
			return static_cast<uint8_t>(a | (b << 3));
		}
	} // namespace

	BlockMesh::BlockMesh(const GameMap &map, SurfaceMap &surface) : map(map), surface(surface) {
		// enough for the longest view, which is half of the map
		constexpr int Reach = 15;
		for (int y = -Reach; y <= Reach; y++)
			for (int x = -Reach; x <= Reach; x++)
				if (x * x + y * y <= Reach * Reach)
					offsets.push_back({static_cast<int8_t>(x), static_cast<int8_t>(y)});
		std::sort(offsets.begin(), offsets.end(), [](Offset a, Offset b) {
			return a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y;
		});
		surface.SetListener([this](int x, int y) {
			chunks[y / Size * PerSide + x / Size].outdated = true;
			settled = false;
		});
	}

	BlockMesh::~BlockMesh() {
		surface.SetListener(nullptr);
		for (Chunk &chunk : chunks)
			std::free(chunk.faces);
		for (const Retired &r : retired)
			std::free(r.faces);
	}

	void BlockMesh::Retire(Chunk &chunk) {
		if (!chunk.faces)
			return;
		retired.push_back({chunk.faces, chunk.bytes, FramesInUse});
		retiredBytes += chunk.bytes;
		totalBytes -= chunk.bytes;
		chunk.faces = nullptr;
		std::fill(chunk.count, chunk.count + NumBlockSides, 0);
	}

	void BlockMesh::SetAtmosphere(const Atmosphere &atmosphere) {
		air = &atmosphere;
		if (lights.IsLike(air->GetLights()))
			return;
		lights = air->GetLights();
		for (Chunk &chunk : chunks)
			chunk.outdated = true;
		settled = false;
	}

	float BlockMesh::GetDistance(int cx, int cy) const {
		// the map repeats itself, so take the shorter way
		const auto along = [](int c, float e) {
			float d = static_cast<float>(c * Size) + Size * 0.5f - e;
			d -= floorf(d * (1.f / 512.f) + 0.5f) * 512.f;
			return std::max(fabsf(d) - Size * 0.5f, 0.f);
		};
		const float x = along(cx, eye.x), y = along(cy, eye.y);
		return sqrtf(x * x + y * y);
	}

	bool BlockMesh::HasDetail(const Chunk &chunk, float distance, float slack) const {
		return distance >= DetailDistance || (chunk.detail != NoDetail &&
		                                      fabsf(chunk.detail - eye.z) <= slack);
	}

	namespace {
		inline bool IsSingle(int z, int detail) {
			return std::abs(z - detail) <= BlockMesh::DetailHeight;
		}
		inline bool SameColor(const BlockFace &a, const BlockFace &b) {
			return a.r == b.r && a.g == b.g && a.b == b.b && a.glow == b.glow;
		}
	} // namespace

	/**
	 * The faces from `begin` on are those of one column that look to `side`, from top to
	 * bottom. Joins them with each other, and then with those of the column before.
	 */
	void BlockMesh::JoinColumn(BlockSide side, std::size_t begin, int detail) {
		std::vector<BlockFace> &list = lists[static_cast<int>(side)];
		const bool alongY = side == BlockSide::West || side == BlockSide::East;
		const int first = FaceSize::Single(side);
		std::size_t end = begin;
		for (std::size_t i = begin; i < list.size();) {
			BlockFace face = list[i];
			int up = 1;
			if (IsSingle(face.z, detail)) {
				i++;
			} else {
				for (i++; i < list.size() && up < FaceSize::MostUp && list[i].z == face.z + up &&
				          SameColor(list[i], face) && !IsSingle(list[i].z, detail);
				     i++)
					up++;
				face.kind = static_cast<uint8_t>(first + (up - 1) * FaceSize::OneUp);
				uint16_t &place = open[static_cast<int>(side)][alongY ? face.x : face.y][face.z];
				if (place < begin) {
					// `place` can be from another chunk, so it has to match in everything
					BlockFace &before = list[place];
					const FaceSize::Extra more = FaceSize::More(before.kind);
					const int along = (alongY ? more.y : more.x) + 1;
					if (before.z == face.z && more.z + 1 == up && SameColor(before, face) &&
					    along < FaceSize::MostAlong &&
					    (alongY ? before.x == face.x && before.y + along == face.y
					            : before.y == face.y && before.x + along == face.x)) {
						before.kind += FaceSize::OneAlong;
						continue;
					}
				}
				place = static_cast<uint16_t>(end);
			}
			list[end++] = face;
		}
		list.resize(end);
	}

	/**
	 * The same for floors and ceilings. The faces from `begin` on are those of one row,
	 * which `Make` has already joined along x.
	 */
	void BlockMesh::JoinRow(BlockSide side, std::size_t begin, int detail) {
		std::vector<BlockFace> &list = lists[static_cast<int>(side)];
		std::size_t end = begin;
		for (std::size_t i = begin; i < list.size(); i++) {
			const BlockFace face = list[i];
			uint16_t &place = open[static_cast<int>(side)][face.x][face.z];
			if (place < begin) {
				BlockFace &before = list[place];
				const FaceSize::Extra more = FaceSize::More(before.kind),
				                      mine = FaceSize::More(face.kind);
				if (before.x == face.x && before.z == face.z && before.y + more.y + 1 == face.y &&
				    more.x == mine.x && more.y + 1 < FaceSize::MostFlat && SameColor(before, face) &&
				    !IsSingle(face.z, detail)) {
					before.kind += FaceSize::OneFlatY;
					continue;
				}
			}
			place = static_cast<uint16_t>(end);
			list[end++] = face;
		}
		list.resize(end);
	}

	void BlockMesh::Make(int cx, int cy) {
		Chunk &chunk = chunks[cy * PerSide + cx];
		Retire(chunk);
		numMade++;
		for (auto &list : lists)
			list.clear();
		chunk.coarse = isLong && GetDistance(cx, cy) > CoarseDistance + 6.f;
		if (chunk.coarse) {
			MakeCoarse(cx, cy);
			chunk.detail = NoDetail;
			Store(chunk);
			return;
		}
		// a little earlier than it has to be
		const int detail =
		  GetDistance(cx, cy) < DetailDistance + 4.f ? static_cast<int>(eye.z) : +NoDetail;

		int top = 63;
		for (int y = 0; y < Size; y++) {
			std::size_t row[2];
			for (int i = 0; i < 2; i++)
				row[i] = lists[static_cast<int>(BlockSide::Top) + i].size();
			for (int x = 0; x < Size; x++) {
				const int mx = cx * Size + x, my = cy * Size + y;
				std::size_t column[4];
				for (int i = 0; i < 4; i++)
					column[i] = lists[i].size();
				ForEachFace(mx, my, ~0ULL, [&](int z, BlockSide side, uint32_t color) {
					const int number = static_cast<int>(side);
					std::vector<BlockFace> &list = lists[number];
					const BlockFace face = {
					  static_cast<uint8_t>(x),
					  static_cast<uint8_t>(y),
					  static_cast<uint8_t>(z),
					  side == BlockSide::Water ? WaveOf(mx, my)
					                           : static_cast<uint8_t>(FaceSize::Single(side)),
					  static_cast<uint8_t>(color),
					  static_cast<uint8_t>(color >> 8),
					  static_cast<uint8_t>(color >> 16),
					  static_cast<uint8_t>(color >> 24)};
					if (side == BlockSide::Top || side == BlockSide::Bottom) {
						// does it go on from the block before?
						const int i = number - static_cast<int>(BlockSide::Top);
						uint16_t &place = openRow[i][z];
						if (place >= row[i] && place < list.size() && !IsSingle(z, detail)) {
							BlockFace &before = list[place];
							const int along = FaceSize::More(before.kind).x + 1;
							if (before.z == z && before.x + along == x && along < FaceSize::MostFlat &&
							    SameColor(before, face)) {
								before.kind += FaceSize::OneFlatX;
								return;
							}
						}
						place = static_cast<uint16_t>(list.size());
					}
					list.push_back(face);
				});
				for (int i = 0; i < 4; i++)
					JoinColumn(static_cast<BlockSide>(i), column[i], detail);
				top = std::min(top, SurfaceMap::Top(surface.At(mx, my)));
			}
			for (int i = 0; i < 2; i++)
				JoinRow(static_cast<BlockSide>(static_cast<int>(BlockSide::Top) + i), row[i], detail);
		}
		chunk.top = static_cast<uint8_t>(top);
		chunk.detail = static_cast<int16_t>(detail);
		Store(chunk);
	}

	uint32_t BlockMesh::GetColor(int x, int y, int z, BlockSide side) const {
		x &= 511;
		y &= 511;
		const uint32_t cell = surface.At(x, y);
		const bool isTop = z == SurfaceMap::Top(cell), shaded = (cell & SurfaceMap::Shaded) != 0;
		const uint32_t color =
		  isTop ? cell & SurfaceMap::ColorMask : SurfaceMap::ShownColor(map.GetColor(x, y, z));
		Atmosphere::Level level;
		if (side == BlockSide::Bottom)
			level = Atmosphere::Ceiling;
		else if (side >= BlockSide::Top)
			level = isTop ? (shaded ? Atmosphere::ShadedTop : Atmosphere::Top)
			              : (surface.IsSunny(x, y, z) ? Atmosphere::Top : Atmosphere::Foot);
		else if (isTop)
			level = shaded ? Atmosphere::ShadedSide
			               : (side == BlockSide::North ? Atmosphere::SunnySide : Atmosphere::Side);
		else
			level = side == BlockSide::North && surface.IsSunny(x, y, z) ? Atmosphere::SunnySide
			                                                             : Atmosphere::Side;
		return air->Light(color, level);
	}

	void BlockMesh::MakeCoarse(int cx, int cy) {
		constexpr int Half = Size / 2;
		// Something is solid if any of its four blocks is. So there are no holes, also next to
		// chunks that are not coarse: from there, the other two rows of blocks count.
		uint64_t solid[Half][Half];
		const auto column = [&](int x, int y) {
			return map.GetSolidMapWrapped(cx * Size + x, cy * Size + y);
		};
		Chunk &chunk = chunks[cy * PerSide + cx];
		uint64_t all = 0;
		for (int j = 0; j < Half; j++)
			for (int i = 0; i < Half; i++) {
				const int x = i * 2, y = j * 2;
				all |= solid[j][i] =
				  column(x, y) | column(x + 1, y) | column(x, y + 1) | column(x + 1, y + 1);
			}
		chunk.top = static_cast<uint8_t>(all ? CountTrailingZeros(all) : 63);

		const auto add = [&](BlockSide side, int i, int j, int z, int size, uint32_t color) {
			// a face is one of the block that it belongs to
			const int x = i * 2 + (side == BlockSide::East), y = j * 2 + (side == BlockSide::South);
			lists[static_cast<int>(side)].push_back(
			  {static_cast<uint8_t>(x), static_cast<uint8_t>(y), static_cast<uint8_t>(z),
			   static_cast<uint8_t>(size), static_cast<uint8_t>(color), static_cast<uint8_t>(color >> 8),
			   static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 24)});
		};
		// halfway between two colours
		const auto mix = [](uint32_t a, uint32_t b) {
			return (a & b) + (((a ^ b) & 0xfefefefeU) >> 1);
		};
		for (int j = 0; j < Half; j++)
			for (int i = 0; i < Half; i++) {
				const uint64_t own = solid[j][i];
				const int x = cx * Size + i * 2, y = cy * Size + j * 2;
				// tops and ceilings: the colour is from two of the blocks that have such a face
				const auto addFlat = [&](uint64_t faces, BlockSide side) {
					for (; faces; faces &= faces - 1) {
						const int z = CountTrailingZeros(faces);
						uint32_t color = 0;
						int found = 0;
						for (int k = 0; k < 4 && found < 2; k++) {
							// opposite corners first
							const int kx = x + ((k & 1) ^ (k >> 1)), ky = y + (k & 1);
							if (!((map.GetSolidMapWrapped(kx, ky) >> z) & 1))
								continue;
							const uint32_t one = GetColor(kx, ky, z, side);
							color = found++ ? mix(color, one) : one;
						}
						if (side == BlockSide::Top && z == 63)
							add(BlockSide::Water, i, j, z, WaterSize::Double + WaveOf(x, y) % WaterSize::Double, color);
						else
							add(side, i, j, z, FaceSize::Single(side) + FaceSize::OneFlatX + FaceSize::OneFlatY,
							    color);
					}
				};
				addFlat(own & ~(own << 1), BlockSide::Top);
				addFlat(own & ~(own >> 1) & ~(1ULL << 63), BlockSide::Bottom);

				static constexpr int Ways[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
				for (int s = 0; s < 4; s++) {
					const BlockSide side = static_cast<BlockSide>(s);
					const int ni = i + Ways[s][0], nj = j + Ways[s][1];
					// the two blocks on this side
					const bool alongY = s < 2;
					const int ax = s == 1 ? 1 : 0, ay = s == 3 ? 1 : 0;
					const int bx = alongY ? ax : 1, by = alongY ? 1 : ay;
					const uint64_t next =
					  ni >= 0 && nj >= 0 && ni < Half && nj < Half
					    ? solid[nj][ni]
					    : column(i * 2 + ax + Ways[s][0], j * 2 + ay + Ways[s][1]) &
					        column(i * 2 + bx + Ways[s][0], j * 2 + by + Ways[s][1]);
					const uint64_t first = column(i * 2 + ax, j * 2 + ay);
					for (uint64_t faces = own & ~next; faces;) {
						const int z = CountTrailingZeros(faces);
						// as far down as it looks the same
						const auto colorAt = [&](int at) {
							const auto isSolid = [&](int bitX, int bitY) {
								return ((column(i * 2 + bitX, j * 2 + bitY) >> at) & 1) != 0;
							};
							if ((first >> at) & 1)
								return GetColor(x + ax, y + ay, at, side);
							if (isSolid(bx, by))
								return GetColor(x + bx, y + by, at, side);
							// only one of the two behind them is there
							const int backX = alongY ? 1 - ax : ax, backY = alongY ? ay : 1 - ay;
							if (isSolid(backX, backY))
								return GetColor(x + backX, y + backY, at, side);
							return GetColor(x + (alongY ? 1 - ax : 1), y + (alongY ? 1 : 1 - ay), at, side);
						};
						const uint32_t color = colorAt(z);
						int up = 1;
						for (; up < FaceSize::MostUp && z + up < 64 && ((faces >> (z + up)) & 1); up++) {
							const uint32_t other = colorAt(z + up);
							bool same = true;
							for (int k = 0; k < 24; k += 8)
								same &= std::abs(static_cast<int>((color >> k) & 255U) -
								                 static_cast<int>((other >> k) & 255U)) < 40;
							if (!same)
								break;
						}
						faces &= ~(((1ULL << up) - 1) << z);
						add(side, i, j, z,
						    FaceSize::Single(side) + FaceSize::OneAlong + (up - 1) * FaceSize::OneUp, color);
					}
				}
			}
	}

	void BlockMesh::Store(Chunk &chunk) {
		constexpr int NumBands = 64 / BandSize;
		uint32_t size = 0;
		for (int i = 0; i < NumBlockSides; i++) {
			uint16_t inBand[NumBands] = {};
			for (const BlockFace &face : lists[i])
				inBand[face.z / BandSize]++;
			// The DMA controller takes them in pairs. A face from another step does not do for
			// that: nobody would look whether the GS can draw it.
			uint16_t sum = 0;
			for (int band = 0; band < NumBands; band++) {
				chunk.above[i][band] = sum;
				sum += (inBand[band] + 1) & ~1;
			}
			chunk.first[i] = size;
			chunk.count[i] = sum;
			size += sum;
		}
		// The DMA controller takes 16 bytes at a time, and VIF1 reads what is left of
		// the last ones as commands. 0 does nothing.
		chunk.bytes = std::max<uint32_t>((size * sizeof(BlockFace) + 63) & ~63U, 64U);
		chunk.faces = static_cast<BlockFace *>(memalign(64, chunk.bytes));
		if (!chunk.faces)
			throw std::bad_alloc();
		std::memset(static_cast<void *>(chunk.faces), 0, chunk.bytes);
		for (int i = 0; i < NumBlockSides; i++) {
			uint16_t next[NumBands];
			std::copy(chunk.above[i], chunk.above[i] + NumBands, next);
			BlockFace *const out = chunk.faces + chunk.first[i];
			for (const BlockFace &face : lists[i])
				out[next[face.z / BandSize]++] = face;
			// the last one a second time, where there is an odd number of them
			for (const uint16_t end : next)
				if (end & 1)
					out[end] = out[end - 1];
		}
		chunk.outdated = false;
		totalBytes += chunk.bytes;
	}

	bool BlockMesh::Forget(int distance) {
		const int ex = static_cast<int>(floorf(eye.x)) >> 4, ey = static_cast<int>(floorf(eye.y)) >> 4;
		Chunk *furthest = nullptr;
		for (int i = 0; i < PerSide * PerSide; i++) {
			Chunk &chunk = chunks[i];
			if (!chunk.faces || frame - chunk.lastUse < FramesToKeep)
				continue;
			// the shorter way around
			const int dx = ((i % PerSide - ex + PerSide / 2) & (PerSide - 1)) - PerSide / 2,
			          dy = ((i / PerSide - ey + PerSide / 2) & (PerSide - 1)) - PerSide / 2;
			if (dx * dx + dy * dy > distance) {
				distance = dx * dx + dy * dy;
				furthest = &chunk;
			}
		}
		if (furthest) {
			Retire(*furthest);
			settled = false;
		}
		return furthest != nullptr;
	}

	void BlockMesh::Update(spades::Vector3 newEye, float radius) {
		eye = newEye;
		isLong = radius > UsualRadius;
		frame++;
		for (std::size_t i = 0; i < retired.size();) {
			if (--retired[i].framesLeft > 0) {
				i++;
				continue;
			}
			std::free(retired[i].faces);
			retiredBytes -= retired[i].bytes;
			retired[i] = retired.back();
			retired.pop_back();
		}

		if (!mostBytes) {
			// what others may still need, like the picture of the map screen
			constexpr int Reserve = 2560 * 1024;
			const int left = static_cast<int>(std::min<std::size_t>(GetFreeMemory(), 16 << 20));
			mostBytes = static_cast<uint32_t>(
			  std::max(1 << 20, std::min(left + static_cast<int>(totalBytes) - Reserve, 9 << 20)));
			usualBytes = mostBytes / 9 * 7;
		}

		const int ex = static_cast<int>(floorf(eye.x)) >> 4, ey = static_cast<int>(floorf(eye.y)) >> 4;
		const int reach = static_cast<int>(radius) / Size + 2;
		// Not more than one after this much time, or the game would not run smoothly.
		constexpr double MostTime = 0.003;
		double start = 0.;
		int toMake = 2, toUpdate = 4;
		// If nothing has changed, only those need a look where the eye can have come closer
		// than `DetailDistance`.
		constexpr int NearReach = static_cast<int>(DetailDistance + 12.f) / Size + 2;
		const bool onlyNear = settled && ex == settledX && ey == settledY && reach == settledReach;
		bool complete = true;
		for (const Offset &o : offsets) {
			const int away = o.x * o.x + o.y * o.y;
			if (away > reach * reach || (onlyNear && away > NearReach * NearReach))
				break;
			if (!toMake && !toUpdate) {
				complete = false;
				break;
			}
			const int cx = (ex + o.x) & (PerSide - 1), cy = (ey + o.y) & (PerSide - 1);
			const Chunk &chunk = chunks[cy * PerSide + cx];
			if (chunk.faces) {
				const auto along = [](int c, float e) {
					return std::max(fabsf(static_cast<float>(c * Size) + Size * 0.5f - e) - Size * 0.5f,
					                0.f);
				};
				const float x = along(ex + o.x, eye.x), y = along(ey + o.y, eye.y);
				const float distance = sqrtf(x * x + y * y);
				const bool needed = !HasDetail(chunk, distance, DetailSlack);
				if (!needed) {
					const bool wanted = chunk.outdated || HasWrongSize(chunk, distance) ||
					                    !HasDetail(chunk, distance - 2.f, DetailSlack - 2) ||
					                    (chunk.detail != NoDetail && distance > DetailDistance + 12.f);
					if (!wanted)
						continue;
					complete = false;
					if (!toUpdate)
						continue;
				}
				toUpdate = std::max(toUpdate - 1, 0);
			} else {
				complete = false;
				if (!toMake)
					continue;
				// this one matters more than one that is further away
				if (totalBytes > usualBytes && !Forget(away)) {
					toMake = 0;
					continue;
				}
				toMake--;
			}
			if (start == 0.)
				start = GetSeconds();
			Make(cx, cy);
			if (GetSeconds() - start > MostTime)
				toMake = toUpdate = 0;
		}
		settled = complete;
		settledX = ex;
		settledY = ey;
		settledReach = reach;
		for (int i = 0; i < 4 && totalBytes > usualBytes; i++)
			if (!Forget(totalBytes > mostBytes ? -1 : reach * reach))
				break;
	}
} // namespace ps2
