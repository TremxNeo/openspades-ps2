// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// Reads maps in the ngmap format. The file is written here, in the simplest way the format
// allows: packed without making it smaller, and with a colour of its own for every block.

#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameMapLoader.h>
#include <Core/MemoryStream.h>

#include "../src/map_loader.h"
#include "check.h"

using spades::Handle;
using spades::MemoryStream;
using spades::client::GameMap;
using spades::client::GameMapLoader;

namespace {
	enum { Side = GameMap::DefaultWidth, Layers = GameMap::DefaultDepth };

	/** What lies outside at the sides is air, but the lowest layer is ground everywhere. */
	bool Solid(const GameMap &map, int x, int y, int z) {
		if (z >= Layers - 1)
			return true;
		return x >= 0 && y >= 0 && z >= 0 && x < Side && y < Side && map.IsSolid(x, y, z);
	}
	bool Visible(const GameMap &map, int x, int y, int z) {
		return Solid(map, x, y, z) &&
		       !(Solid(map, x - 1, y, z) && Solid(map, x + 1, y, z) && Solid(map, x, y - 1, z) &&
		         Solid(map, x, y + 1, z) && Solid(map, x, y, z - 1) && Solid(map, x, y, z + 1));
	}

	std::string Contents(const GameMap &map) {
		std::string out;
		auto put = [&](uint64_t value, int bytes) {
			for (; bytes--; value >>= 8)
				out += static_cast<char>(value & 255);
		};
		put(0x1145148a, 4);
		put(Side, 2);
		put(Side, 2);
		put(Layers, 2);
		put(100, 1);
		for (int y = 0; y < Side; y++) {
			for (int i = 0; i < Side; i++) {
				const uint64_t solid = map.GetSolidMapWrapped((y & 1) ? Side - 1 - i : i, y);
				if (i & 1) { // as bits, or as the heights where it changes
					put(0x1f, 1);
					put(solid, 8);
					continue;
				}
				put(0, 1);
				for (int z = 0; z < Layers;) {
					const bool first = z == 0, is = (solid >> z) & 1;
					while (z < Layers && ((solid >> z) & 1) == is)
						z++;
					put(z | (first && is ? 0x80 : 0), 1);
				}
			}
		}
		put(0, 4); // no pictures
		for (int cellY = 0; cellY < Side; cellY += 8)
			for (int cellX = 0; cellX < Side; cellX += 8)
				for (int i = 0; i < Layers / 8; i++) {
					const int cellZ = ((cellX & 8) ? Layers / 8 - 1 - i : i) * 8;
					std::string colours;
					for (int x = 0; x < 8; x++)
						for (int j = 0; j < 8; j++)
							for (int k = 0; k < 8; k++) {
								const int atX = cellX + x, atY = cellY + ((x & 1) ? 7 - j : j),
								          atZ = cellZ + ((j & 1) ? 7 - k : k);
								if (!Visible(map, atX, atY, atZ))
									continue;
								const uint32_t colour = map.GetColor(atX, atY, atZ);
								for (int shift = 0; shift < 24; shift += 8)
									colours += static_cast<char>(colour >> shift);
							}
					if (!colours.empty()) {
						put(0x17, 1);
						out += colours;
					}
				}
		return out;
	}

	/** A file of zstd's in which nothing is packed. */
	std::string Wrap(const std::string &contents) {
		constexpr std::size_t Block = 1 << 17;
		std::string out("\x28\xb5\x2f\xfd\x00\x38", 6); // a window as large as a block
		for (std::size_t at = 0; at < contents.size(); at += Block) {
			const std::size_t size = std::min(Block, contents.size() - at);
			const std::size_t header = size << 3 | (at + size == contents.size() ? 1 : 0);
			for (int shift = 0; shift < 24; shift += 8)
				out += static_cast<char>(header >> shift);
			out.append(contents, at, size);
		}
		return out;
	}

	Handle<GameMap> Read(const std::string &file) {
		GameMapLoader loader;
		// the first pieces are small, as they might be from a server
		for (std::size_t at = 0; at < file.size();) {
			const std::size_t size = std::min<std::size_t>(at < 6 ? 3 : 8192, file.size() - at);
			loader.AddRawChunk(file.data() + at, size);
			at += size;
		}
		loader.MarkEOF();
		loader.WaitComplete();
		return loader.TakeGameMap();
	}
	std::string Refusal(const std::string &file) {
		try {
			Read(file);
		} catch (const std::exception &e) {
			return e.what();
		}
		return "";
	}
} // namespace

void CheckNGMap(const std::vector<unsigned char> &vxl) {
	MemoryStream stream(reinterpret_cast<const char *>(vxl.data()), vxl.size());
	const Handle<GameMap> map{GameMap::Load(&stream), false};
	const std::string contents = Contents(*map), file = Wrap(contents);

	float last = 0.f;
	bool forwards = true;
	int steps = 0;
	ps2::onMapProgress = [&](float progress) {
		forwards = forwards && progress >= last && progress <= 1.f;
		last = progress;
		steps++;
	};
	const Handle<GameMap> read = Read(file);
	ps2::onMapProgress = {};
	Check(forwards && last == 1.f && steps > 100, "an ngmap says how far it has been read");

	int shapes = 0, colours = 0;
	for (int x = 0; x < Side; x++)
		for (int y = 0; y < Side; y++) {
			shapes += map->GetSolidMapWrapped(x, y) != read->GetSolidMapWrapped(x, y);
			for (int z = 0; z < Layers; z++)
				colours += Visible(*map, x, y, z) && map->GetColor(x, y, z) != read->GetColor(x, y, z);
		}
	Check(!shapes, "a map sent as an ngmap has the same blocks");
	Check(!colours, "in the same colours");

	Check(Refusal(file.substr(0, file.size() / 2)).find("damaged") != std::string::npos &&
	        Refusal(file.substr(0, file.size() - 1)).find("damaged") != std::string::npos &&
	        Refusal(file.substr(0, 4)).find("damaged") != std::string::npos,
	      "half of an ngmap is not a map");
	Check(!Refusal(Wrap(contents + "x")).empty(), "nor is one that goes on after its end");
	std::string other = contents;
	other[5] = 4; // 1024 blocks wide
	Check(Refusal(Wrap(other)).find("size") != std::string::npos, "nor one of another size");
	other = contents;
	other[contents.find('\x17', contents.size() - 4096)] = 0x08;
	Check(!Refusal(Wrap(other)).empty(), "nor one with colours of an unknown kind");
	other = file;
	other[5] = '\x78'; // 32 MiB to look back in
	Check(Refusal(other).find("memory") != std::string::npos,
	      "one that needs too much memory says so");
}
