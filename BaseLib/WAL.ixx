module;
#include <cstddef>
#include <cstring>
#include <cctype>
#include <cstdint>
#include <Windows.h>
#include <io.h>
#include <cstdio>

export module Base.WAL;
import <limits>;
import <filesystem>;
import <functional>;
import <optional>;
import <vector>;
import <stdexcept>;
import <type_traits>;
import <fstream>;
import <string>;
import <mutex>;
import <array>;
import <algorithm>;
import <atomic>;
import <chrono>;

export namespace Base {
#pragma pack(push ,1)
	struct WALHeader
	{
		uint32_t magic;
		uint16_t type;
		uint16_t length; // 페이로드 길이 (바이트)
		// LSN(Log Sequence Number)은 기록 순서와 위치를 나타낸다. 복구 시 영속 저장소에 기록된 LSN과 비교한다.
		uint64_t lsn; // 상위 32비트는 세그먼트 번호, 하위 32비트는 세그먼트 내 바이트 오프셋
		uint32_t crc;
	};
#pragma pack(pop)

	// 정책: 읽을 수 없는 세그먼트와 손상된 닫힌 세그먼트는 격리한다.
	//       마지막 세그먼트의 불완전한 꼬리는 잘라내고, 세그먼트 삭제 시 활성 파일은 보존한다.
	// 동기화: 기록과 회전은 m_mutex, 파일 핸들 수명은 m_syncMutex로 보호한다.
	//           두 락을 함께 잡을 때는 m_mutex → m_syncMutex 순서다.
	class WAL {
	public:
		WAL() = delete;
		WAL(const WAL&) = delete;
		WAL& operator=(const WAL&) = delete;
		WAL(WAL&&) = delete;
		WAL& operator=(WAL&&) = delete;
		WAL(std::string f, uint32_t limit, const std::function<void (const WALHeader&, const std::byte* payload)>& a) : m_fileName(f), LIMIT(limit)
		{
			auto parent = std::filesystem::path(m_fileName).parent_path();
			if (!parent.empty())
				std::filesystem::create_directories(parent);
			generate_crc_table();
			auto [seg, offset, hadReplayFailures] = Replay(a);
			m_segment = seg;
			m_offset = offset;
			m_hadReplayFailures = hadReplayFailures;

			if (!OpenSegment(m_segment))
				throw std::runtime_error("open failed");
			m_writeBuf.reserve(1000);
		}
		~WAL() {
			std::lock_guard<std::mutex> lock(m_mutex);
			std::lock_guard<std::mutex> lock2(m_syncMutex);
			if (m_fp) {
				fflush(m_fp); // CRT 버퍼를 OS에 넘긴다.
				FlushFileBuffers(m_handle); // OS 버퍼를 디스크에 기록한다.
				fclose(m_fp);
				m_fp = nullptr;
			}
		}

		bool HadReplayFailures() const { return m_hadReplayFailures; }
		uint32_t CurrentSegment() {
			std::lock_guard<std::mutex> lock(m_mutex);
			return m_segment;
		}

		bool Fsync() {
			// 제약: 앞선 Fsync가 dirty를 내린 직후에도 디스크 flush가 진행 중일 수 있다.
			std::lock_guard<std::mutex> fsyncLock(m_fsyncMutex);
			if (!dirty.load(std::memory_order_acquire))
				return true;
			{
				std::lock_guard<std::mutex> lock(m_mutex);
				if (!m_fp)
					return false;
				dirty.store(false, std::memory_order_release);
			}
			{
				std::lock_guard<std::mutex> lock(m_syncMutex);
				if (m_handle == INVALID_HANDLE_VALUE || !FlushFileBuffers(m_handle)) {
					dirty.store(true, std::memory_order_release);
					return false;
				}
			}
			return true;
		}

		uint64_t Write(const std::byte* payload, size_t len, uint16_t type, uint64_t minimumLsn = 0) {
			if (len > std::numeric_limits<uint16_t>::max() - sizeof(WALHeader))
				return 0;
			std::lock_guard<std::mutex> lock(m_mutex);
			if (!m_fp) {
				if (!OpenSegment(m_segment))
					return 0;
			}
			m_writeBuf.resize(sizeof(WALHeader) + len);
			size_t recordSize = sizeof(WALHeader) + len;
			if (((static_cast<uint64_t>(m_segment) << 32) | m_offset) <= minimumLsn) {
				if ((minimumLsn >> 32) >= std::numeric_limits<uint32_t>::max() || !RotateSegmentLocked(static_cast<uint32_t>(minimumLsn >> 32) + 1))
					return 0;
			}
			if (m_offset + recordSize > LIMIT) {
				if (!RotateSegmentLocked())
					return 0;
			}

			WALHeader* header = reinterpret_cast<WALHeader*>(m_writeBuf.data());
			header->magic = MAGIC;
			header->type = type;
			header->length = static_cast<uint16_t>(len);
			header->lsn = (static_cast<uint64_t>(m_segment) << 32) | m_offset;
			header->crc = 0;

			std::memcpy(m_writeBuf.data() + sizeof(WALHeader), payload, len);
			header->crc = calculate_crc32(m_writeBuf.data(), recordSize);

            if (fwrite(m_writeBuf.data(), recordSize, 1, m_fp) != 1 || fflush(m_fp) != 0) {
                // 제약: fclose가 남은 버퍼를 쓸 수 있으므로 파일을 닫은 뒤 실패한 기록을 잘라낸다.
                {
                    std::lock_guard syncLock(m_syncMutex);
                    fclose(m_fp);
                    m_fp = nullptr;
                    m_handle = INVALID_HANDLE_VALUE;
                }
                m_tailRepairPending = true;
                RepairTailLocked();
                return 0;
            }

			m_offset += static_cast<uint32_t>(recordSize);
			dirty.store(true, std::memory_order_release);
			return header->lsn;
		}

		void TruncateBefore(uint32_t boundary) {
			uint32_t limit;
			{
				std::lock_guard<std::mutex> lock(m_mutex);
				limit = (boundary < m_segment) ? boundary : m_segment;
			}
			for (auto& [num, path] : FindSegments()) {
				if (num < limit) {
					std::error_code ec;
					std::filesystem::remove(path, ec); // 실패하면 다음 정리에서 다시 시도한다.
				}
			}
		}

	private:
		std::string m_fileName;
		FILE* m_fp = nullptr;

		HANDLE m_handle = INVALID_HANDLE_VALUE;
		std::mutex m_syncMutex;
		std::mutex m_fsyncMutex;
		std::mutex m_mutex;
		uint32_t m_segment = 1;
		uint32_t m_offset = 0;
		std::vector<std::byte> m_writeBuf;

		std::atomic<bool> dirty = false;
		bool m_tailRepairPending = false;
		bool m_hadReplayFailures = false;

		uint32_t LIMIT = 0;
		const uint32_t MAGIC = 0xA2DFFD2A;
		std::array<uint32_t, 256> CRC_TABLE{};

		void generate_crc_table() {
			for (uint32_t i = 0; i < 256; ++i) {
				uint32_t c = i;
				for (int j = 0; j < 8; ++j) {
					c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
				}
				CRC_TABLE[i] = c;
			}
		}

		uint32_t calculate_crc32(const void* data, size_t len) const {
			const std::byte* p = static_cast<const std::byte*>(data);
			uint32_t crc = 0xFFFFFFFF;

			for (size_t i = 0; i < len; i++) {
				crc = (crc >> 8) ^ CRC_TABLE[(crc ^ std::to_integer<uint8_t>(p[i])) & 0xFF];
			}

			return ~crc;
		}

		std::vector<std::pair<uint64_t, std::string>> FindSegments() const {
			namespace fs = std::filesystem;
			fs::path p(m_fileName);
			fs::path dir = p.has_parent_path() ? p.parent_path() : fs::path(".");
			std::string base = p.filename().string() + ".";
			std::vector<std::pair<uint64_t, std::string>> segs;
			if (!fs::exists(dir))
				return segs;

			for (auto& e : fs::directory_iterator(dir)) {
				if (!e.is_regular_file())
					continue;
				std::string name = e.path().filename().string();
				if (name.size() <= base.size() || name.compare(0, base.size(), base) != 0)
					continue;
				std::string suffix = name.substr(base.size());
				if (suffix.empty() || !std::all_of(suffix.begin(), suffix.end(),
					[](unsigned char c) {
						return std::isdigit(c);
					}))
					continue;
				segs.emplace_back(std::stoull(suffix), e.path().string());
			}
			std::sort(segs.begin(), segs.end());
			return segs;
		}

		void QuarantineSegment(const std::string& path) const {
			auto stamp = std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::system_clock::now().time_since_epoch()).count();
			std::error_code ec;
			// 제약: 숫자 접미사를 바꿔 다음 복구와 삭제 대상에서 제외한다.
			std::filesystem::rename(path, path + ".corrupt." + std::to_string(stamp), ec);
		}

		bool ReadValidRecord(const std::byte* record, size_t available, WALHeader& header) {
			if (available < sizeof(WALHeader))
				return false;

			std::memcpy(&header, record, sizeof(WALHeader));
			const size_t recordSize = sizeof(WALHeader) + header.length;
			if (header.magic != MAGIC || recordSize > available)
				return false;

			// 제약: CRC는 헤더와 페이로드 전체를 검사하며, 계산할 때 헤더의 crc 필드를 0으로 둔다.
			m_writeBuf.assign(record, record + recordSize);
			reinterpret_cast<WALHeader*>(m_writeBuf.data())->crc = 0;
			return calculate_crc32(m_writeBuf.data(), recordSize) == header.crc;
		}

		std::optional<uint32_t> ReplaySegment(const std::string& path, bool isFinal, const std::function<void(const WALHeader&, const std::byte* payload)>& apply) {
			std::ifstream in(path, std::ios::binary);
			if (!in)
				return std::nullopt;

			std::error_code sizeError;
			const auto fileSize = std::filesystem::file_size(path, sizeError);
			if (sizeError)
				return std::nullopt;

			std::vector<std::byte> buf(static_cast<size_t>(fileSize));
			if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size())))
				return std::nullopt;

			size_t pos = 0;
			while (pos < buf.size()) {
				WALHeader header;
				const auto* record = buf.data() + pos;
				if (!ReadValidRecord(record, buf.size() - pos, header))
					break;

				apply(header, record + sizeof(WALHeader));
				pos += sizeof(WALHeader) + header.length;
			}

			const auto validOffset = static_cast<uint32_t>(pos);
			if (pos < buf.size()) {
				if (!isFinal)
					return std::nullopt;

				in.close();
				// 제약: 깨진 꼬리 뒤에 이어 쓰거나 다음 복구에서 손상된 닫힌 세그먼트로 격리되는 일을 막는다.
				std::filesystem::resize_file(path, validOffset);
			}
			return validOffset;
		}

		std::tuple<uint32_t, uint32_t, bool> Replay(const std::function<void(const WALHeader&, const std::byte* payload)>& apply) {
			auto segs = FindSegments();
			if (segs.empty())
				return { 1, 0, false };

			const uint64_t finalSeg = segs.back().first;
			uint32_t validOffset = 0;
			std::vector<std::string> corrupted;

			for (const auto& [num, path] : segs) {
				const bool isFinal = (num == finalSeg);
				const auto offset = ReplaySegment(path, isFinal, apply);
				if (!offset)
					corrupted.push_back(path);
				else if (isFinal)
					validOffset = *offset;
			}

			if (corrupted.empty())
				return { static_cast<uint32_t>(finalSeg), validOffset, false };

			// 제약: 기존 LSN보다 큰 값을 발급하도록 마지막 번호 다음 세그먼트에서 재개한다.
			for (auto& p : corrupted)
				QuarantineSegment(p);
			return { static_cast<uint32_t>(finalSeg) + 1, 0, true };
		}

        bool RepairTailLocked() { // 마지막으로 성공한 기록의 끝까지 파일을 자른다.
            if (!m_tailRepairPending)
                return true;
            std::error_code error;
            std::filesystem::resize_file(m_fileName + "." + std::to_string(m_segment), m_offset, error);
            if (error)
                return false;
            m_tailRepairPending = false;
            return true;
        }

		bool OpenSegment(uint32_t segment)
		{
            if (!RepairTailLocked())
                return false;
			std::string path = m_fileName + "." + std::to_string(segment);

			FILE* fp = nullptr;
			if (fopen_s(&fp, path.c_str(), "ab+") != 0)
				return false;

			int fd = _fileno(fp);
			HANDLE h = (HANDLE)_get_osfhandle(fd); // CRT 파일 디스크립터에서 Windows 핸들을 얻는다.
			if (h == INVALID_HANDLE_VALUE)
			{
				fclose(fp);
				return false;
			}
			{
				std::lock_guard<std::mutex> lock(m_syncMutex);
				m_fp = fp;
				m_handle = h;
			}
			m_segment = segment;
			return true;
		}

		bool RotateSegmentLocked(uint32_t minimumSegment = 0)
		{
			if (!m_fp)
				return OpenSegment(m_segment);

			if (fflush(m_fp) != 0)
				return false;

			{
				std::lock_guard<std::mutex> lock(m_syncMutex);
				if (!FlushFileBuffers(m_handle))
					return false;
				fclose(m_fp);
				m_fp = nullptr;
				m_handle = INVALID_HANDLE_VALUE;
			}


			uint32_t nextSegment = std::max(m_segment + 1, minimumSegment);

			if (!OpenSegment(nextSegment))
				return false;

			m_offset = 0;
			return true;
		}
	};
}
