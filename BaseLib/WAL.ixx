module;
#include <cstddef>
#include <cstring>
#include <cctype>
#include <cstdint>
#include <Windows.h>
#include <io.h>      // _chsize_s, _get_osfhandle
#include <cstdio>    // FILE*, fopen_s

export module Base.WAL;
import <limits>;
import <filesystem>;
import <functional>;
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
		uint16_t length; // payload len
		uint64_t lsn; // LSN = (seg << 32) | offset
		uint32_t crc;
	};
#pragma pack(pop)
	// [WALHeader] [Payload]

	class WAL {
		// Wrtie ahead Logging

		// truncate 규칙
		// 운영 중 truncate(recoveryLSN 기반) : 닫힌 옛 세그먼트만 삭제 → 활성 세그먼트 번호 유지 → 자동으로 안전
		// shutdown truncate : 전부 flush 후 옛 세그먼트 삭제 + 빈 세그먼트 N + 1 생성(N 재사용 금지)
		// 종료 로직에서 순서만 잘 지켜주면 됨.

		std::string m_fileName;
		FILE* m_fp = nullptr; // fstream은 OS 핸들을 노출하지 않아 fsync 불가.

		HANDLE m_handle = INVALID_HANDLE_VALUE; // POSIX 포팅 시: fd + fsync()로 대체
		std::mutex m_syncMutex; // fsync 중 handle이 닫히는것 방지
		std::mutex m_fsyncMutex; // concurrent Fsync 호출의 완료 순서를 직렬화
		std::mutex m_mutex;
		uint32_t m_segment = 1; // LSN 상위 32비트
		uint32_t m_offset = 0; // 현재 byte offset
		std::vector<std::byte> m_writeBuf;

		std::atomic<bool> dirty = false;  // fsync
		bool m_tailRepairPending = false;
		bool m_degraded = false; // 재기동 시 닫힌 세그먼트 손상으로 격리가 발생했는지

		uint32_t LIMIT = 0;
		const uint32_t MAGIC = 0xA2DFFD2A;
		std::array<uint32_t, 256> CRC_TABLE{};
		// CRC는 체크섬 용도

		// CRC32 테이블 생성 함수
		void generate_crc_table() {
			for (uint32_t i = 0; i < 256; ++i) {
				uint32_t c = i;
				for (int j = 0; j < 8; ++j) {
					c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
				}
				CRC_TABLE[i] = c;
			}
		}

		// CRC32 계산 함수
		uint32_t calculate_crc32(const void* data, size_t len) const {
			const std::byte* p = static_cast<const std::byte*>(data);
			uint32_t crc = 0xFFFFFFFF;

			for (size_t i = 0; i < len; i++) {
				crc = (crc >> 8) ^ CRC_TABLE[(crc ^ std::to_integer<uint8_t>(p[i])) & 0xFF];
			}

			return ~crc;
		}

		// 디렉토리에서 "base.<번호>" 세그먼트를 찾아 번호순 정렬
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

		// 손상된 세그먼트를 세그먼트 네임스페이스 밖으로 옮긴다.
		// - FindSegments()의 "숫자 suffix" 규칙에 걸리지 않아 재기동마다 재replay되지 않는다
		// - TruncateBefore()의 삭제 대상에서도 빠져 사후 분석용으로 남는다
		void QuarantineSegment(const std::string& path) const {
			auto stamp = std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::system_clock::now().time_since_epoch()).count();
			std::error_code ec;
			std::filesystem::rename(path, path + ".corrupt." + std::to_string(stamp), ec);
		}

		// 이어쓸 segment, 그 segment의 offset, 닫힌 세그먼트 손상 여부
		std::tuple<uint32_t, uint32_t, bool> Replay(const std::function<void(const WALHeader&, const std::byte* payload)>& apply) {
			auto segs = FindSegments();
			if (segs.empty())
				return { 1, 0, false };

			// 번호순 정렬이므로 마지막이 활성 세그먼트.
			const uint64_t finalSeg = segs.back().first;
			uint32_t validOffset = 0;
			std::vector<std::string> corrupted;

			for (auto& [num, path] : segs) {
				const bool isFinal = (num == finalSeg);

				std::ifstream in(path, std::ios::binary);
				if (!in) {
					// 파일은 있는데 열리지 않음 — 활성 세그먼트라도 정상 크래시가 아니다.
					// full image 로깅이라 뒤 세그먼트가 앞을 덮으므로 replay는 계속한다.
					corrupted.push_back(path);
					continue;
				}

				// 세그먼트 전체를 한 번에 읽는다. 크기를 얻거나 읽는 데 실패하면 열리지 않은 경우와 같이 처리한다.
				std::error_code sizeError;
				const auto fileSize = std::filesystem::file_size(path, sizeError);
				std::vector<std::byte> buf(sizeError ? 0 : static_cast<size_t>(fileSize));
				if (sizeError || !in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()))) {
					corrupted.push_back(path);
					continue;
				}
				size_t pos = 0;
				while (pos + sizeof(WALHeader) <= buf.size()) {
					WALHeader h;
					std::memcpy(&h, buf.data() + pos, sizeof(WALHeader));

					if (h.magic != MAGIC)
						break;                                    // 깨짐
					size_t recordSize = sizeof(WALHeader) + h.length;
					if (pos + recordSize > buf.size())
						break;                                    // 길이가 파일 밖 -> 쓰다 만 레코드

					// CRC 검증: 레코드 사본에서 crc 필드만 0으로 만들고 전체 재계산
					m_writeBuf.assign(buf.begin() + pos, buf.begin() + pos + recordSize);
					reinterpret_cast<WALHeader*>(m_writeBuf.data())->crc = 0;
					if (calculate_crc32(m_writeBuf.data(), recordSize) != h.crc)
						break;                                    // 체크섬 불일치

					apply(h, buf.data() + pos + sizeof(WALHeader));
					pos += recordSize;
				}

				if (isFinal) {
					validOffset = static_cast<uint32_t>(pos);   // torn tail 절단 지점 (정상 크래시)
					in.close();
					// 마지막 세그먼트의 torn tail은 항상 자른다.
					// - 이 세그먼트에 이어 쓰는 경우: ab+ 모드는 깨진 꼬리 뒤에 그대로 이어 쓰므로 먼저 잘라야 한다.
					// - 닫힌 세그먼트 손상으로 다음 번호에서 재개하는 경우: 이 세그먼트는 다음 재기동부터
					//   닫힌 세그먼트로 검사되므로, 꼬리를 남기면 손상으로 오판해 격리한다.
					if (pos < buf.size())
						std::filesystem::resize_file(path, validOffset);
				}
				else if (pos < buf.size())
					corrupted.push_back(path);  // 이미 fsync된 세그먼트가 깨짐 — 비정상
			}

			if (corrupted.empty())
				return { static_cast<uint32_t>(finalSeg), validOffset, false };

			// 손상 구간에 이어쓰면 새로 발급되는 LSN이 뒤 세그먼트의 LSN보다 작아져
			// 복구 판정(lsn > dbLsn)이 조용히 무력화된다. 번호를 절대 재사용하지 않는다.
			for (auto& p : corrupted)
				QuarantineSegment(p);
			return { static_cast<uint32_t>(finalSeg) + 1, 0, true };
		}

        bool RepairTailLocked() {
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
			HANDLE h = (HANDLE)_get_osfhandle(fd);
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

	public:
		WAL() = delete;
		WAL(std::string f, uint32_t limit, const std::function<void (const WALHeader&, const std::byte* payload)>& a) : m_fileName(f), LIMIT(limit)
		{
			auto parent = std::filesystem::path(m_fileName).parent_path();
			if (!parent.empty())
				std::filesystem::create_directories(parent);
			generate_crc_table();
			auto [seg, offset, degraded] = Replay(a);
			m_segment = seg;
			m_offset = offset;
			m_degraded = degraded;

			if (!OpenSegment(m_segment))
				throw std::runtime_error("open failed");
			m_writeBuf.reserve(1000);
		}
		~WAL() {
			std::lock_guard<std::mutex> lock(m_mutex);
			std::lock_guard<std::mutex> lock2(m_syncMutex);
			if (m_fp) {
				fflush(m_fp);              // CRT 버퍼 → OS
				FlushFileBuffers(m_handle); // OS → 디스크 (마지막 records까지 durable하게)
				fclose(m_fp);
				m_fp = nullptr;
			}
		}

		bool ReplayDegraded() const { return m_degraded; }
		uint32_t CurrentSegment() {
			std::lock_guard<std::mutex> lock(m_mutex);
			return m_segment;
		}

		bool Fsync() {
			// 다른 호출이 dirty를 먼저 내린 뒤 실제 FlushFileBuffers를 수행 중인 동안
			// true를 조기 반환하지 않도록 전체 fsync 구간을 직렬화한다.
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
				if (!FlushFileBuffers(m_handle)) {
					dirty.store(true, std::memory_order_release);
					return false;
				}
			}
			return true;
		}

		// 성공한 Write는 CRT 버퍼를 OS로 전달한다. 디스크 영속성은 Fsync가 별도로 확인한다.
		// payload는 ( key + result ) 형태로 만들어서 넘기기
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
			// 새로 기록할 LSN이 기존 인벤토리의 lastLsn보다 작아지는 것을 방지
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
			header->crc = 0;   // crc 필드는 0으로 crc 값 계산, crc 검증 시 crc 필드는 0으로 세팅.

			std::memcpy(m_writeBuf.data() + sizeof(WALHeader), payload, len);
			header->crc = calculate_crc32(m_writeBuf.data(), recordSize);

			// wal 기록 실패는 durability를 더이상 보장할 수 없는 상황 -> 추가 작업 block
			// seg가 1부터 시작이기 때문에 0을 Invalid lsn으로.
            if (fwrite(m_writeBuf.data(), recordSize, 1, m_fp) != 1 || fflush(m_fp) != 0) {
                // fclose can retry buffered output, so close before truncating the unacknowledged tail.
                {
                    std::lock_guard syncLock(m_syncMutex);
                    fclose(m_fp);
                    m_fp = nullptr;
                    m_handle = INVALID_HANDLE_VALUE;
                }
                m_tailRepairPending = true;
                RepairTailLocked(); // A failed repair is retried before any subsequent append.
                return 0;
            }

			m_offset += static_cast<uint32_t>(recordSize); // len을 uint16_t 범위로 검사했다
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
					std::filesystem::remove(path, ec); // 실패해도 무시 — 다음 truncate가 재시도
				}
			}
		}
	};
}
