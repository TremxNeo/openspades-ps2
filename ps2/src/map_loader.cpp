// OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
//
// The same class as in `Client/GameMapLoader.cpp`, without its thread: the map is
// decoded in one go once all of it has arrived.

#include "map_loader.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <vector>

#include <Client/GameMap.h>
#include <Client/GameMapLoader.h>
#include <Core/Debug.h>
#include <Core/DeflateStream.h>
#include <Core/Exception.h>
#include <Core/IRunnable.h>
#include <Core/Thread.h>

namespace ps2 {
	std::function<void(float)> onMapProgress;
}

namespace spades {
	namespace client {
		namespace {
			/** Keeps what is written until it is read, and no longer. */
			class ChunkStream : public IStream {
				std::deque<std::vector<char>> chunks;
				std::size_t position = 0;

			public:
				void Write(const void *data, std::size_t size) override {
					const char *const bytes = static_cast<const char *>(data);
					chunks.emplace_back(bytes, bytes + size);
				}
				void WriteByte(int byte) override {
					const char c = static_cast<char>(byte);
					Write(&c, 1);
				}
				std::size_t Read(void *data, std::size_t size) override {
					char *out = static_cast<char *>(data);
					std::size_t total = 0;
					while (total < size && !chunks.empty()) {
						const std::vector<char> &chunk = chunks.front();
						const std::size_t part = std::min(size - total, chunk.size() - position);
						std::memcpy(out + total, chunk.data() + position, part);
						total += part;
						position += part;
						if (position == chunk.size()) {
							chunks.pop_front();
							position = 0;
						}
					}
					return total;
				}
				/** Whether the 4 bytes of `magic` come next. */
				bool StartsWith(const char *magic) const {
					std::size_t at = position, matching = 0;
					for (const std::vector<char> &chunk : chunks) {
						for (; at < chunk.size() && matching < 4; at++)
							if (chunk[at] != magic[matching++])
								return false;
						if (matching == 4)
							return true;
						at = 0;
					}
					return false;
				}
				int ReadByte() override {
					unsigned char c;
					return Read(&c, 1) ? c : -1;
				}
			};
		} // namespace

		struct GameMapLoader::Result {
			std::exception_ptr exceptionThrown;
			Handle<GameMap> gameMap;
		};
		struct GameMapLoader::Decoder : public IRunnable {
			void Run() override {}
		};

		GameMapLoader::GameMapLoader() : rawDataWriter(new ChunkStream()), progressCell{0} {}
		GameMapLoader::~GameMapLoader() {}

		void GameMapLoader::AddRawChunk(const char *bytes, std::size_t numBytes) {
			rawDataWriter->Write(bytes, numBytes);
		}

		void GameMapLoader::MarkEOF() {}
		bool GameMapLoader::IsComplete() const { return resultCell.operator bool(); }
		float GameMapLoader::GetProgress() {
			return static_cast<float>(progressCell.load(std::memory_order_relaxed)) / (512 * 512);
		}

		void GameMapLoader::WaitComplete() {
			auto result = stmp::make_unique<Result>();
			try {
				auto onProgress = [this](int columns) {
					progressCell.store(columns);
					if (ps2::onMapProgress && (columns & 1023) == 0)
						ps2::onMapProgress(GetProgress());
				};
				GameMap *map;
				// zlib's streams never begin like this
				if (static_cast<ChunkStream &>(*rawDataWriter).StartsWith("\x28\xb5\x2f\xfd")) {
					map = GameMap::LoadNGMap(rawDataWriter.get(), onProgress);
				} else {
					DeflateStream inflate(rawDataWriter.get(), CompressModeDecompress, false);
					map = GameMap::Load(&inflate, onProgress);
				}
				result->gameMap = Handle<GameMap>{map, false};
			} catch (...) {
				result->exceptionThrown = std::current_exception();
			}
			rawDataWriter.reset();
			resultCell.store(std::move(result));
		}

		Handle<GameMap> GameMapLoader::TakeGameMap() {
			std::unique_ptr<Result> result = resultCell.take();
			SPAssert(result);
			if (!result->gameMap)
				std::rethrow_exception(result->exceptionThrown);
			return std::move(result->gameMap);
		}
	} // namespace client
} // namespace spades
