/****************************************************************************
** Copyright (c) 2001-2014
**
** This file is part of the QuickFIX FIX Engine
**
** This file may be distributed under the terms of the quickfixengine.org
** license as defined by quickfixengine.org and appearing in the file
** LICENSE included in the packaging of this file.
**
** This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING THE
** WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
**
** See http://www.quickfixengine.org/LICENSE for licensing information.
**
** Contact ask@quickfixengine.org if any conditions of this licensing are
** not clear to you.
**
****************************************************************************/

#ifdef _MSC_VER
#include "stdafx.h"
#else
#include "config.h"
#endif

#include "InfiniteFrameAdapter.h"

#include "DataDictionaryProvider.h"
#include "InfiniteCompleteFrame.h"
#include "InfiniteSessionClassification.h"
#include "TimeRange.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef IRFQ_INFINITE_EMBED_DICTIONARIES
struct InfiniteEmbeddedDictionary {
  const unsigned char *data;
  std::size_t size;
};

#ifdef IRFQ_INFINITE_EMBED_PERPS_DICTIONARY
extern "C" const InfiniteEmbeddedDictionary irfq_infinite_embedded_dictionaries_v1[3];
constexpr std::size_t INFINITE_EMBEDDED_DICTIONARY_COUNT = 3;
#else
extern "C" const InfiniteEmbeddedDictionary irfq_infinite_embedded_dictionaries_v1[2];
constexpr std::size_t INFINITE_EMBEDDED_DICTIONARY_COUNT = 2;
#endif
#endif

namespace {
constexpr std::array<std::uint8_t, 8> STATE_MAGIC{{'I', 'R', 'F', 'Q', 'N', 'S', '2', 0}};
constexpr char PROFILE_DOMAIN[] = "IRFQ-FIX-SESSION-PROFILE-V1";
constexpr char NATIVE_STATE_DOMAIN[] = "IRFQ-FIX-NATIVE-STATE-V1";
constexpr char EVENT_PAYLOAD_DOMAIN[] = "IRFQ-FIX-ABI-V2-EVENT-PAYLOAD-V1";
constexpr char EVENT_IDENTITY_DOMAIN[] = "IRFQ-FIX-ABI-V2-EVENT-V1";
constexpr char DECISION_SUBJECT_DOMAIN[] = "IRFQ-FIX-ABI-V2-DECISION-SUBJECT-V1";
constexpr char REBORROW_DOMAIN[] = "IRFQ-FIX-ABI-V2-REBORROW-V1";
constexpr char QUEUE_ROW_DOMAIN[] = "IRFQ-FIX-ABI-V2-QUEUE-ROW-V1";
constexpr char QUEUE_ERASE_DOMAIN[] = "IRFQ-FIX-ABI-V2-QUEUE-ERASE-V1";
constexpr std::uint64_t SESSION_FLAGS_MASK = UINT64_C(0x1ff);
constexpr std::uint64_t SESSION_FLAG_ENABLED = UINT64_C(1);
constexpr std::uint32_t RECOVERY_NONE = 0;
constexpr std::uint32_t RECOVERY_RESEND_REQUEST = 1;
constexpr std::uint32_t RECOVERY_LOGON_789 = 2;
constexpr std::uint32_t RECOVERY_PHASE_NONE = 0;
constexpr std::uint32_t RECOVERY_PHASE_PEER_PREFIX = 1;
constexpr std::uint32_t RECOVERY_PHASE_LOGON_RESPONSE = 2;
constexpr std::uint32_t RECOVERY_PHASE_STORED_RANGE = 3;
constexpr std::uint32_t RECOVERY_PHASE_FINAL_GAP_FILL = 4;
constexpr std::uint32_t CONTINUATION_NONE = 0;
constexpr std::uint32_t CONTINUATION_RESEND = 1;
constexpr std::uint32_t CONTINUATION_QUEUED_INBOUND = 2;
constexpr std::uint32_t CONTINUATION_APPLICATION_BLOCK = 3;
constexpr std::uint32_t CONTINUATION_READ_RESULT = 4;
#ifdef IRFQ_INFINITE_EMBED_DICTIONARIES
constexpr char INFINITE_DEFAULT_CUSTOM_APPLICATION_VERSION[] = "INFINITE-RFQ-1.0.0";
constexpr char INFINITE_TRANSPORT_DICTIONARY_ID[] = "INFINITE-FIXT11";
constexpr char INFINITE_APPLICATION_DICTIONARY_ID[] = "INFINITE-RFQ-1.0.0-EP299";
constexpr std::size_t INFINITE_TRANSPORT_DICTIONARY_SIZE = 9242;
constexpr std::size_t INFINITE_APPLICATION_DICTIONARY_SIZE = 80027;
constexpr std::array<std::uint8_t, 32> INFINITE_TRANSPORT_DICTIONARY_SHA256{{
    0x75, 0xec, 0xae, 0x39, 0x57, 0xf5, 0xf5, 0xb0, 0xcc, 0x86, 0x13, 0xac, 0x89, 0x76, 0xbb, 0x33,
    0xdf, 0xe3, 0xe2, 0xed, 0xf0, 0x12, 0xcd, 0xf3, 0x60, 0x87, 0xb3, 0x49, 0xad, 0x5f, 0x85, 0xe5,
}};
constexpr std::array<std::uint8_t, 32> INFINITE_APPLICATION_DICTIONARY_SHA256{{
    0xce, 0xec, 0x6c, 0xa9, 0x8a, 0x3e, 0x38, 0x9a, 0xd4, 0xe5, 0xef, 0xe5, 0x26, 0x13, 0x83, 0x8a,
    0x14, 0x04, 0xcd, 0xa1, 0x6e, 0x81, 0xed, 0x15, 0xbd, 0xd3, 0xe5, 0x80, 0x4c, 0x0f, 0xc7, 0xfe,
}};
#ifdef IRFQ_INFINITE_EMBED_PERPS_DICTIONARY
constexpr char INFINITE_PERPS_DEFAULT_CUSTOM_APPLICATION_VERSION[] = "INFINITE-RFQ-PERPS-1.0.0";
constexpr char INFINITE_PERPS_APPLICATION_DICTIONARY_ID[] = "INFINITE-RFQ-PERPS-1.0.0-EP299";
constexpr std::size_t INFINITE_PERPS_APPLICATION_DICTIONARY_SIZE = 59591;
constexpr std::array<std::uint8_t, 32> INFINITE_PERPS_APPLICATION_DICTIONARY_SHA256{{
    0xfc, 0x9b, 0xcb, 0xbc, 0x56, 0xc8, 0x07, 0xfb, 0x81, 0xc4, 0x83, 0xd1, 0x7b, 0x41, 0x13, 0xb7,
    0xd8, 0xf8, 0x2c, 0xb1, 0xd9, 0x45, 0xdc, 0xc6, 0x35, 0xb9, 0x8c, 0xa5, 0xf5, 0x4f, 0x9a, 0x8f,
}};
#endif
#endif

class DeclaredLimit final : public std::exception {};
class ProhibitedCredentialOrEncryption final : public std::exception {};

struct Range {
  std::uintptr_t begin{0};
  std::uintptr_t end{0};
  bool empty{true};
};

bool range(const void *pointer, std::uint64_t length, Range &result) noexcept {
  if (length == 0) {
    result = {};
    return true;
  }
  if (pointer == nullptr || length > std::numeric_limits<std::uintptr_t>::max()) {
    return false;
  }
  const auto begin = reinterpret_cast<std::uintptr_t>(pointer);
  const auto size = static_cast<std::uintptr_t>(length);
  if (begin > std::numeric_limits<std::uintptr_t>::max() - size) {
    return false;
  }
  result = {begin, begin + size, false};
  return true;
}

bool overlaps(const Range &left, const Range &right) noexcept {
  return !left.empty && !right.empty && left.begin < right.end && right.begin < left.end;
}

template <typename T> bool aligned(const T *pointer) noexcept {
  return pointer != nullptr && reinterpret_cast<std::uintptr_t>(pointer) % alignof(T) == 0;
}

template <typename T> bool validInputHeader(const T *value) noexcept {
  return value->header.structure_size == sizeof(T)
         && value->header.abi_version == IRFQ_INFINITE_FRAME_ADAPTER_ABI_VERSION_V2 && value->header.reserved == 0;
}

template <typename T> bool validOutputHeader(const T *value) noexcept {
  return value->header.structure_size == sizeof(T)
         && value->header.abi_version == IRFQ_INFINITE_FRAME_ADAPTER_ABI_VERSION_V2 && value->header.reserved == 0;
}

template <typename T> void clearResponse(T *response) noexcept {
  const auto structureSize = response->header.structure_size;
  const auto abiVersion = response->header.abi_version;
  *response = {};
  response->header.structure_size = structureSize;
  response->header.abi_version = abiVersion;
}

template <typename T> irfq_infinite_status_v2 publish(T *response, irfq_infinite_status_v2 status) noexcept {
  if (aligned(response)) {
    response->header.status = status;
  }
  return status;
}

template <typename Request, typename Response>
irfq_infinite_status_v2 validateEnvelopeBeforeClear(const Request *request, Response *response) noexcept {
  if (!aligned(response)) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  if (!aligned(request)) {
    return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
  }
  if (!validInputHeader(request) || !validOutputHeader(response)) {
    return publish(response, IRFQ_INFINITE_STATUS_ABI_MISMATCH_V2);
  }
  Range requestRange;
  Range responseRange;
  if (!range(request, sizeof(*request), requestRange) || !range(response, sizeof(*response), responseRange)
      || overlaps(requestRange, responseRange)) {
    return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
  }
  return IRFQ_INFINITE_STATUS_OK_V2;
}

template <typename Request, typename Response>
irfq_infinite_status_v2 validateEnvelope(const Request *request, Response *response) noexcept {
  const auto status = validateEnvelopeBeforeClear(request, response);
  if (status != IRFQ_INFINITE_STATUS_OK_V2) {
    return status;
  }
  clearResponse(response);
  return IRFQ_INFINITE_STATUS_OK_V2;
}

bool sliceRange(const irfq_infinite_slice_v2 &slice, std::uint64_t maximum, Range &result) noexcept {
  return slice.length <= maximum && range(slice.data, slice.length, result);
}

bool disjoint(const Range &candidate, const std::vector<Range> &ranges) noexcept {
  return std::none_of(ranges.begin(), ranges.end(), [&candidate](const Range &other) {
    return overlaps(candidate, other);
  });
}

void scrubBytes(void *data, std::size_t size) noexcept {
  auto *byte = static_cast<volatile std::uint8_t *>(data);
  while (size != 0) {
    *byte++ = 0;
    --size;
  }
}

#ifdef IRFQ_INFINITE_TEST_SUPPORT
bool allZeroBytes(const void *data, std::size_t size) noexcept {
  const auto *bytes = static_cast<const volatile std::uint8_t *>(data);
  for (std::size_t index = 0; index < size; ++index) {
    if (bytes[index] != 0) {
      return false;
    }
  }
  return true;
}

struct Sha256ScrubObservationState {
  bool enabled{false};
  std::array<std::uint32_t, 4> counts{};
};

thread_local Sha256ScrubObservationState sha256ScrubObservation;
#endif

class Sha256 {
public:
  Sha256() noexcept = default;
  Sha256(const Sha256 &) = delete;
  Sha256 &operator=(const Sha256 &) = delete;

  ~Sha256() noexcept {
    scrubBytes(m_block.data(), m_block.size());
    scrubBytes(m_state.data(), m_state.size() * sizeof(m_state.front()));
    scrubBytes(&m_bits, sizeof(m_bits));
    scrubBytes(&m_used, sizeof(m_used));
#ifdef IRFQ_INFINITE_TEST_SUPPORT
    if (sha256ScrubObservation.enabled) {
      ++sha256ScrubObservation.counts[0];
      const bool clean = allZeroBytes(m_block.data(), m_block.size())
                         && allZeroBytes(m_state.data(), m_state.size() * sizeof(m_state.front()))
                         && allZeroBytes(&m_bits, sizeof(m_bits)) && allZeroBytes(&m_used, sizeof(m_used));
      sha256ScrubObservation.counts[1] += clean ? 1 : 0;
    }
#endif
  }

  void update(const std::uint8_t *data, std::size_t length) noexcept {
    m_bits += static_cast<std::uint64_t>(length) * 8;
    while (length != 0) {
      const auto count = std::min(length, m_block.size() - m_used);
      std::memcpy(m_block.data() + m_used, data, count);
      m_used += count;
      data += count;
      length -= count;
      if (m_used == m_block.size()) {
        transform();
        m_used = 0;
      }
    }
  }

  std::array<std::uint8_t, 32> finish() noexcept {
    m_block[m_used++] = 0x80;
    if (m_used > 56) {
      std::fill(m_block.begin() + m_used, m_block.end(), 0);
      transform();
      m_used = 0;
    }
    std::fill(m_block.begin() + m_used, m_block.begin() + 56, 0);
    for (unsigned index = 0; index < 8; ++index) {
      m_block[63 - index] = static_cast<std::uint8_t>(m_bits >> (index * 8));
    }
    transform();
    std::array<std::uint8_t, 32> result{};
    for (std::size_t index = 0; index < m_state.size(); ++index) {
      for (unsigned byte = 0; byte < 4; ++byte) {
        result[index * 4 + byte] = static_cast<std::uint8_t>(m_state[index] >> ((3 - byte) * 8));
      }
    }
    return result;
  }

private:
  static std::uint32_t rotate(std::uint32_t value, unsigned count) noexcept {
    return (value >> count) | (value << (32 - count));
  }

  void transform() noexcept {
    static constexpr std::array<std::uint32_t, 64> constants{
        {0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
         0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
         0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
         0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
         0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
         0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
         0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
         0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2}};
    std::array<std::uint32_t, 64> words{};
    for (std::size_t index = 0; index < 16; ++index) {
      words[index] = static_cast<std::uint32_t>(m_block[index * 4]) << 24
                     | static_cast<std::uint32_t>(m_block[index * 4 + 1]) << 16
                     | static_cast<std::uint32_t>(m_block[index * 4 + 2]) << 8 | m_block[index * 4 + 3];
    }
    for (std::size_t index = 16; index < words.size(); ++index) {
      const auto s0 = rotate(words[index - 15], 7) ^ rotate(words[index - 15], 18) ^ (words[index - 15] >> 3);
      const auto s1 = rotate(words[index - 2], 17) ^ rotate(words[index - 2], 19) ^ (words[index - 2] >> 10);
      words[index] = words[index - 16] + s0 + words[index - 7] + s1;
    }
    auto a = m_state[0];
    auto b = m_state[1];
    auto c = m_state[2];
    auto d = m_state[3];
    auto e = m_state[4];
    auto f = m_state[5];
    auto g = m_state[6];
    auto h = m_state[7];
    for (std::size_t index = 0; index < words.size(); ++index) {
      const auto s1 = rotate(e, 6) ^ rotate(e, 11) ^ rotate(e, 25);
      const auto choice = (e & f) ^ (~e & g);
      const auto first = h + s1 + choice + constants[index] + words[index];
      const auto s0 = rotate(a, 2) ^ rotate(a, 13) ^ rotate(a, 22);
      const auto majority = (a & b) ^ (a & c) ^ (b & c);
      const auto second = s0 + majority;
      h = g;
      g = f;
      f = e;
      e = d + first;
      d = c;
      c = b;
      b = a;
      a = first + second;
    }
    m_state[0] += a;
    m_state[1] += b;
    m_state[2] += c;
    m_state[3] += d;
    m_state[4] += e;
    m_state[5] += f;
    m_state[6] += g;
    m_state[7] += h;
    scrubBytes(words.data(), words.size() * sizeof(words.front()));
#ifdef IRFQ_INFINITE_TEST_SUPPORT
    if (sha256ScrubObservation.enabled) {
      ++sha256ScrubObservation.counts[2];
      sha256ScrubObservation.counts[3] += allZeroBytes(words.data(), words.size() * sizeof(words.front())) ? 1 : 0;
    }
#endif
  }

  std::array<std::uint32_t, 8> m_state{
      {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}};
  std::array<std::uint8_t, 64> m_block{};
  std::uint64_t m_bits{0};
  std::size_t m_used{0};
};

std::uint32_t read32(const std::uint8_t *bytes) noexcept {
  return static_cast<std::uint32_t>(bytes[0]) << 24 | static_cast<std::uint32_t>(bytes[1]) << 16
         | static_cast<std::uint32_t>(bytes[2]) << 8 | bytes[3];
}

std::uint64_t read64(const std::uint8_t *bytes) noexcept {
  std::uint64_t value = 0;
  for (unsigned index = 0; index < 8; ++index) {
    value = value << 8 | bytes[index];
  }
  return value;
}

std::int64_t readI64(const std::uint8_t *bytes) noexcept {
  const auto value = read64(bytes);
  std::int64_t result = 0;
  std::memcpy(&result, &value, sizeof(result));
  return result;
}

bool nonzero(const std::uint8_t *bytes, std::size_t length) noexcept {
  return std::any_of(bytes, bytes + length, [](std::uint8_t byte) { return byte != 0; });
}

struct CborValue {
  enum class Type {
    Unsigned,
    Bytes,
    Boolean
  } type{Type::Unsigned};
  std::uint64_t number{0};
  const std::uint8_t *bytes{nullptr};
  std::size_t length{0};
  bool boolean{false};
};

class CborReader {
public:
  CborReader(const std::uint8_t *bytes, std::size_t length)
      : m_cursor(bytes),
        m_end(bytes + length) {}

  bool array(std::uint64_t expected) noexcept {
    std::uint8_t major = 0;
    std::uint64_t value = 0;
    return head(major, value) && major == 4 && value == expected;
  }

  bool value(CborValue &result) noexcept {
    if (m_cursor == m_end) {
      return false;
    }
    const auto *begin = m_cursor;
    std::uint8_t major = 0;
    std::uint64_t argument = 0;
    if (!head(major, argument)) {
      return false;
    }
    if (major == 0) {
      result = {CborValue::Type::Unsigned, argument, nullptr, 0, false};
      return true;
    }
    if (major == 2) {
      if (argument > static_cast<std::uint64_t>(m_end - m_cursor)) {
        m_cursor = begin;
        return false;
      }
      result = {CborValue::Type::Bytes, 0, m_cursor, static_cast<std::size_t>(argument), false};
      m_cursor += argument;
      return true;
    }
    if (major == 7 && (argument == 20 || argument == 21)) {
      result = {CborValue::Type::Boolean, 0, nullptr, 0, argument == 21};
      return true;
    }
    m_cursor = begin;
    return false;
  }

  bool done() const noexcept { return m_cursor == m_end; }

private:
  bool head(std::uint8_t &major, std::uint64_t &argument) noexcept {
    if (m_cursor == m_end) {
      return false;
    }
    const auto initial = *m_cursor++;
    major = initial >> 5;
    const auto additional = initial & 0x1f;
    if (additional < 24) {
      argument = additional;
      return true;
    }
    const unsigned width = additional == 24   ? 1
                           : additional == 25 ? 2
                           : additional == 26 ? 4
                           : additional == 27 ? 8
                                              : 0;
    if (width == 0 || static_cast<std::size_t>(m_end - m_cursor) < width) {
      return false;
    }
    argument = 0;
    for (unsigned index = 0; index < width; ++index) {
      argument = argument << 8 | *m_cursor++;
    }
    const std::uint64_t minimum = width == 1   ? 24
                                  : width == 2 ? 256
                                  : width == 4 ? UINT64_C(65536)
                                               : UINT64_C(4294967296);
    return argument >= minimum;
  }

  const std::uint8_t *m_cursor;
  const std::uint8_t *m_end;
};

struct Profile {
  std::array<std::uint8_t, 32> digest{};
  std::array<std::uint8_t, 32> binding{};
  std::string beginString;
  std::string venueCompId;
  std::string venueSubId;
  std::string venueLocationId;
  std::string participantCompId;
  std::string participantSubId;
  std::string participantLocationId;
  std::string qualifier;
  std::string profileName;
  std::string defaultCustomApplicationVersion;
  std::string transportDictionaryId;
  std::array<std::uint8_t, 32> transportDictionarySha256{};
  std::string applicationDictionaryId;
  std::array<std::uint8_t, 32> applicationDictionarySha256{};
  std::uint32_t heartbeatMode{0};
  std::uint32_t scheduleMode{0};
  std::array<std::uint32_t, 8> schedule{};
  std::uint32_t configuredHeartbeat{0};
  std::uint32_t minimumHeartbeat{0};
  std::uint32_t maximumHeartbeat{0};
  std::uint32_t logonTimeout{0};
  std::uint32_t logoutTimeout{0};
  std::uint32_t timestampPrecision{0};
  std::uint32_t maximumLatency{0};
  bool sendRedundantResendRequests{false};
  bool checkCompId{false};
  bool checkLatency{false};
  bool resetOnLogon{false};
  bool resetOnLogout{false};
  bool resetOnDisconnect{false};
  bool refreshOnLogon{false};
  bool persistMessages{false};
  bool validateLengthAndChecksum{false};
  bool sendNextExpectedMsgSeqNum{false};
};

bool printable(const CborValue &value, std::size_t minimum, std::size_t maximum) noexcept {
  if (value.type != CborValue::Type::Bytes || value.length < minimum || value.length > maximum) {
    return false;
  }
  return std::all_of(value.bytes, value.bytes + value.length, [](std::uint8_t byte) {
    return byte >= 0x21 && byte <= 0x7e;
  });
}

bool bytesEqual(const CborValue &value, const char *expected) noexcept {
  const auto length = std::strlen(expected);
  return value.type == CborValue::Type::Bytes && value.length == length
         && std::equal(value.bytes, value.bytes + value.length, reinterpret_cast<const std::uint8_t *>(expected));
}

bool unsigned32(const CborValue &value) noexcept {
  return value.type == CborValue::Type::Unsigned && value.number <= UINT32_MAX;
}

bool weeklyLogonContained(const std::array<CborValue, 50> &fields) noexcept {
  const auto position
      = [&fields](std::size_t day) { return fields[day].number * UINT64_C(86400) + fields[day + 1].number; };
  const auto distance = [](std::uint64_t start, std::uint64_t value) {
    constexpr std::uint64_t WEEK_SECONDS = UINT64_C(7) * 86400;
    return value >= start ? value - start : WEEK_SECONDS - start + value;
  };
  const auto sessionStart = position(12);
  const auto sessionEnd = position(14);
  const auto logonAbsoluteStart = position(16);
  const auto logonAbsoluteEnd = position(18);
  if (sessionStart == sessionEnd) {
    return true;
  }
  if (logonAbsoluteStart == logonAbsoluteEnd) {
    return false;
  }
  const auto logonStart = distance(sessionStart, logonAbsoluteStart);
  const auto logonEnd = distance(sessionStart, logonAbsoluteEnd);
  const auto sessionEndOffset = distance(sessionStart, sessionEnd);
  return logonStart <= logonEnd && logonEnd <= sessionEndOffset;
}

bool parseProfile(const irfq_infinite_slice_v2 &config, Profile &profile) {
  if (config.length == 0 || config.length > 4096 || config.data == nullptr) {
    return false;
  }
  CborReader reader(config.data, static_cast<std::size_t>(config.length));
  std::array<CborValue, 50> fields{};
  if (!reader.array(fields.size())) {
    return false;
  }
  for (auto &field : fields) {
    if (!reader.value(field)) {
      return false;
    }
  }
  if (!reader.done() || fields[0].type != CborValue::Type::Unsigned || fields[0].number != 1
      || !bytesEqual(fields[1], "FIXT.1.1") || !printable(fields[2], 1, 64) || !printable(fields[3], 0, 64)
      || !printable(fields[4], 0, 64) || !printable(fields[5], 1, 64) || !printable(fields[6], 0, 64)
      || !printable(fields[7], 0, 64) || !printable(fields[8], 0, 64) || fields[9].type != CborValue::Type::Bytes
      || fields[9].length != 32 || !nonzero(fields[9].bytes, 32) || fields[10].type != CborValue::Type::Unsigned
      || fields[10].number != 1 || fields[11].type != CborValue::Type::Unsigned
      || (fields[11].number != 1 && fields[11].number != 2)) {
    return false;
  }
  for (std::size_t index = 12; index <= 26; ++index) {
    if (!unsigned32(fields[index])) {
      return false;
    }
  }
  for (std::size_t index = 27; index <= 29; ++index) {
    if (fields[index].type != CborValue::Type::Boolean) {
      return false;
    }
  }
  if (!unsigned32(fields[30])) {
    return false;
  }
  for (std::size_t index = 31; index <= 41; ++index) {
    if (fields[index].type != CborValue::Type::Boolean) {
      return false;
    }
  }
  if (!printable(fields[42], 1, 64) || !unsigned32(fields[43]) || fields[43].number != 10 || !unsigned32(fields[44])
      || fields[44].number != 299 || !printable(fields[45], 1, 64) || !printable(fields[46], 1, 64)
      || fields[47].type != CborValue::Type::Bytes || fields[47].length != 32 || !nonzero(fields[47].bytes, 32)
      || !printable(fields[48], 1, 64) || fields[49].type != CborValue::Type::Bytes || fields[49].length != 32
      || !nonzero(fields[49].bytes, 32)) {
    return false;
  }
  const auto scheduleMode = fields[11].number;
  if ((scheduleMode == 1
       && std::any_of(
           fields.begin() + 12,
           fields.begin() + 20,
           [](const CborValue &field) { return field.number != 0; }))
      || (scheduleMode == 2
          && (fields[12].number > 6 || fields[14].number > 6 || fields[16].number > 6 || fields[18].number > 6
              || fields[13].number > 86399 || fields[15].number > 86399 || fields[17].number > 86399
              || fields[19].number > 86399 || !weeklyLogonContained(fields)))) {
    return false;
  }
  profile.scheduleMode = static_cast<std::uint32_t>(scheduleMode);
  for (std::size_t index = 0; index < profile.schedule.size(); ++index) {
    profile.schedule[index] = static_cast<std::uint32_t>(fields[index + 12].number);
  }
  profile.heartbeatMode = static_cast<std::uint32_t>(fields[20].number);
  profile.configuredHeartbeat = static_cast<std::uint32_t>(fields[21].number);
  profile.minimumHeartbeat = static_cast<std::uint32_t>(fields[22].number);
  profile.maximumHeartbeat = static_cast<std::uint32_t>(fields[23].number);
  profile.logonTimeout = static_cast<std::uint32_t>(fields[24].number);
  profile.logoutTimeout = static_cast<std::uint32_t>(fields[25].number);
  if ((profile.heartbeatMode == 1
       && (profile.configuredHeartbeat == 0 || profile.minimumHeartbeat != profile.configuredHeartbeat
           || profile.maximumHeartbeat != profile.configuredHeartbeat))
      || (profile.heartbeatMode == 2
          && (profile.configuredHeartbeat != 0 || profile.minimumHeartbeat == 0
              || profile.minimumHeartbeat > profile.maximumHeartbeat))
      || (profile.heartbeatMode != 1 && profile.heartbeatMode != 2) || profile.logonTimeout == 0
      || profile.logoutTimeout == 0 || fields[26].number != 6 || !fields[28].boolean || !fields[29].boolean
      || fields[31].boolean || fields[32].boolean || fields[33].boolean || fields[34].boolean || !fields[35].boolean
      || !fields[36].boolean || !fields[37].boolean || !fields[38].boolean || !fields[39].boolean || !fields[40].boolean
      || fields[41].boolean) {
    return false;
  }
  Sha256 sha;
  sha.update(reinterpret_cast<const std::uint8_t *>(PROFILE_DOMAIN), sizeof(PROFILE_DOMAIN) - 1);
  const std::uint8_t prefix[]{0, 0x83, 0x01, 0x02};
  sha.update(prefix, sizeof(prefix));
  if (config.length < 24) {
    const auto header = static_cast<std::uint8_t>(0x40 | config.length);
    sha.update(&header, 1);
  } else if (config.length <= UINT8_MAX) {
    const std::uint8_t header[]{0x58, static_cast<std::uint8_t>(config.length)};
    sha.update(header, sizeof(header));
  } else {
    const std::uint8_t header[]{
        0x59,
        static_cast<std::uint8_t>(config.length >> 8),
        static_cast<std::uint8_t>(config.length)};
    sha.update(header, sizeof(header));
  }
  sha.update(config.data, static_cast<std::size_t>(config.length));
  profile.digest = sha.finish();
  std::copy_n(fields[9].bytes, profile.binding.size(), profile.binding.begin());
  profile.beginString.assign(reinterpret_cast<const char *>(fields[1].bytes), fields[1].length);
  profile.venueCompId.assign(reinterpret_cast<const char *>(fields[2].bytes), fields[2].length);
  profile.venueSubId.assign(reinterpret_cast<const char *>(fields[3].bytes), fields[3].length);
  profile.venueLocationId.assign(reinterpret_cast<const char *>(fields[4].bytes), fields[4].length);
  profile.participantCompId.assign(reinterpret_cast<const char *>(fields[5].bytes), fields[5].length);
  profile.participantSubId.assign(reinterpret_cast<const char *>(fields[6].bytes), fields[6].length);
  profile.participantLocationId.assign(reinterpret_cast<const char *>(fields[7].bytes), fields[7].length);
  profile.qualifier.assign(reinterpret_cast<const char *>(fields[8].bytes), fields[8].length);
  profile.timestampPrecision = static_cast<std::uint32_t>(fields[26].number);
  profile.sendRedundantResendRequests = fields[27].boolean;
  profile.checkCompId = fields[28].boolean;
  profile.checkLatency = fields[29].boolean;
  profile.maximumLatency = static_cast<std::uint32_t>(fields[30].number);
  profile.resetOnLogon = fields[31].boolean;
  profile.resetOnLogout = fields[32].boolean;
  profile.resetOnDisconnect = fields[33].boolean;
  profile.refreshOnLogon = fields[34].boolean;
  profile.persistMessages = fields[35].boolean;
  profile.validateLengthAndChecksum = fields[36].boolean;
  profile.sendNextExpectedMsgSeqNum = fields[37].boolean;
  profile.profileName.assign(reinterpret_cast<const char *>(fields[42].bytes), fields[42].length);
  profile.defaultCustomApplicationVersion.assign(reinterpret_cast<const char *>(fields[45].bytes), fields[45].length);
  profile.transportDictionaryId.assign(reinterpret_cast<const char *>(fields[46].bytes), fields[46].length);
  std::copy_n(fields[47].bytes, profile.transportDictionarySha256.size(), profile.transportDictionarySha256.begin());
  profile.applicationDictionaryId.assign(reinterpret_cast<const char *>(fields[48].bytes), fields[48].length);
  std::copy_n(
      fields[49].bytes,
      profile.applicationDictionarySha256.size(),
      profile.applicationDictionarySha256.begin());
  return true;
}

#ifdef IRFQ_INFINITE_EMBED_DICTIONARIES
struct EmbeddedProfileSelection {
  std::size_t applicationIndex{0};
  std::size_t applicationSize{0};
  const std::array<std::uint8_t, 32> *applicationSha256{nullptr};
};

bool selectEmbeddedProfile(const Profile &profile, EmbeddedProfileSelection &selection) noexcept {
  if (profile.transportDictionaryId != INFINITE_TRANSPORT_DICTIONARY_ID
      || profile.transportDictionarySha256 != INFINITE_TRANSPORT_DICTIONARY_SHA256) {
    return false;
  }
  if (profile.profileName == INFINITE_DEFAULT_CUSTOM_APPLICATION_VERSION
      && profile.defaultCustomApplicationVersion == INFINITE_DEFAULT_CUSTOM_APPLICATION_VERSION
      && profile.applicationDictionaryId == INFINITE_APPLICATION_DICTIONARY_ID
      && profile.applicationDictionarySha256 == INFINITE_APPLICATION_DICTIONARY_SHA256) {
    selection = {1, INFINITE_APPLICATION_DICTIONARY_SIZE, &INFINITE_APPLICATION_DICTIONARY_SHA256};
    return true;
  }
#ifdef IRFQ_INFINITE_EMBED_PERPS_DICTIONARY
  if (profile.profileName == INFINITE_PERPS_DEFAULT_CUSTOM_APPLICATION_VERSION
      && profile.defaultCustomApplicationVersion == INFINITE_PERPS_DEFAULT_CUSTOM_APPLICATION_VERSION
      && profile.applicationDictionaryId == INFINITE_PERPS_APPLICATION_DICTIONARY_ID
      && profile.applicationDictionarySha256 == INFINITE_PERPS_APPLICATION_DICTIONARY_SHA256) {
    selection = {2, INFINITE_PERPS_APPLICATION_DICTIONARY_SIZE, &INFINITE_PERPS_APPLICATION_DICTIONARY_SHA256};
    return true;
  }
#endif
  return false;
}

bool loadVerifiedEmbeddedDictionaries(
    const Profile &profile,
    const InfiniteEmbeddedDictionary *embedded,
    std::size_t embeddedCount,
    FIX::DataDictionaryProvider &dictionaries) {
  EmbeddedProfileSelection selection;
  if (embedded == nullptr || !selectEmbeddedProfile(profile, selection)
      || selection.applicationIndex >= embeddedCount) {
    return false;
  }
  const auto &transport = embedded[0];
  const auto &application = embedded[selection.applicationIndex];
  if (transport.data == nullptr || transport.size != INFINITE_TRANSPORT_DICTIONARY_SIZE || application.data == nullptr
      || application.size != selection.applicationSize) {
    return false;
  }
  Sha256 transportSha256;
  transportSha256.update(transport.data, transport.size);
  Sha256 applicationSha256;
  applicationSha256.update(application.data, application.size);
  if (transportSha256.finish() != INFINITE_TRANSPORT_DICTIONARY_SHA256
      || applicationSha256.finish() != *selection.applicationSha256) {
    return false;
  }
  try {
    std::istringstream transportStream(std::string(reinterpret_cast<const char *>(transport.data), transport.size));
    std::istringstream applicationStream(
        std::string(reinterpret_cast<const char *>(application.data), application.size));
    dictionaries.addTransportDataDictionary(
        FIX::BeginString("FIXT.1.1"),
        std::make_shared<FIX::DataDictionary>(transportStream));
    dictionaries.addApplicationDataDictionary(
        FIX::ApplVerID("10"),
        std::make_shared<FIX::DataDictionary>(applicationStream));
  } catch (const FIX::ConfigError &) {
    return false;
  }
  return true;
}
#endif

bool governedDictionaries(const Profile &profile, FIX::DataDictionaryProvider &dictionaries) {
#ifdef IRFQ_INFINITE_EMBED_DICTIONARIES
  return loadVerifiedEmbeddedDictionaries(
      profile,
      irfq_infinite_embedded_dictionaries_v1,
      INFINITE_EMBEDDED_DICTIONARY_COUNT,
      dictionaries);
#else
  static_cast<void>(profile);
  static_cast<void>(dictionaries);
  return false;
#endif
}

bool scheduledBoundary(const Profile &profile, std::int64_t creationUtcNs, std::int64_t &boundaryUtcNs) noexcept {
  constexpr std::int64_t NANOSECONDS_PER_SECOND = INT64_C(1000000000);
  constexpr std::int64_t SECONDS_PER_DAY = INT64_C(86400);
  constexpr std::int64_t SECONDS_PER_WEEK = INT64_C(604800);
  if (profile.scheduleMode != 2 || creationUtcNs <= 0) {
    return false;
  }
  const auto creationSecond = creationUtcNs / NANOSECONDS_PER_SECOND;
  const auto daysSinceEpoch = creationSecond / SECONDS_PER_DAY;
  const auto weekday = (daysSinceEpoch + 4) % 7;
  const auto secondOfDay = creationSecond % SECONDS_PER_DAY;
  const auto currentWeekSecond = weekday * SECONDS_PER_DAY + secondOfDay;
  const auto targetWeekSecond = static_cast<std::int64_t>(profile.schedule[2]) * SECONDS_PER_DAY + profile.schedule[3];
  auto delta = (targetWeekSecond - currentWeekSecond + SECONDS_PER_WEEK) % SECONDS_PER_WEEK;
  if (delta == 0) {
    delta = SECONDS_PER_WEEK;
  }
  constexpr auto LAST_WHOLE_SECOND = INT64_MAX / NANOSECONDS_PER_SECOND;
  if (creationSecond > LAST_WHOLE_SECOND - delta) {
    return false;
  }
  boundaryUtcNs = (creationSecond + delta) * NANOSECONDS_PER_SECOND;
  return boundaryUtcNs > creationUtcNs;
}

void write32(std::uint8_t *bytes, std::uint32_t value) noexcept {
  for (unsigned index = 0; index < 4; ++index) {
    bytes[index] = static_cast<std::uint8_t>(value >> ((3 - index) * 8));
  }
}

void write64(std::uint8_t *bytes, std::uint64_t value) noexcept {
  for (unsigned index = 0; index < 8; ++index) {
    bytes[index] = static_cast<std::uint8_t>(value >> ((7 - index) * 8));
  }
}

std::array<std::uint8_t, 32> domainDigest(const char *domain, const std::uint8_t *bytes, std::size_t length) noexcept {
  Sha256 sha;
  sha.update(reinterpret_cast<const std::uint8_t *>(domain), std::strlen(domain));
  const std::uint8_t zero = 0;
  sha.update(&zero, 1);
  sha.update(bytes, length);
  return sha.finish();
}

std::array<std::uint8_t, 32> eventIdentity(
    const Profile &profile,
    const irfq_infinite_prepare_request_v2 &request) noexcept {
  const auto payloadDigest
      = domainDigest(EVENT_PAYLOAD_DOMAIN, request.payload.data, static_cast<std::size_t>(request.payload.length));
  Sha256 sha;
  sha.update(reinterpret_cast<const std::uint8_t *>(EVENT_IDENTITY_DOMAIN), sizeof(EVENT_IDENTITY_DOMAIN) - 1);
  const std::uint8_t zero = 0;
  sha.update(&zero, 1);
  sha.update(profile.binding.data(), profile.binding.size());
  std::array<std::uint8_t, 64> fields{};
  write32(fields.data(), request.kind);
  write32(fields.data() + 4, request.stage);
  write32(fields.data() + 8, request.event);
  write32(fields.data() + 12, request.application_block_mode);
  write64(fields.data() + 16, request.expected_epoch);
  write64(fields.data() + 24, request.expected_revision);
  write64(fields.data() + 32, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(fields.data() + 40, static_cast<std::uint64_t>(request.now_utc_ns));
  write32(fields.data() + 48, request.next_original_state);
  write64(fields.data() + 52, request.next_original_value);
  sha.update(fields.data(), 60);
  sha.update(payloadDigest.data(), payloadDigest.size());
  return sha.finish();
}

std::array<std::uint8_t, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2> freshState(
    const Profile &profile,
    std::uint64_t epoch,
    std::int64_t creationTaiNs,
    std::int64_t creationUtcNs) noexcept {
  std::array<std::uint8_t, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2> state{};
  std::copy(STATE_MAGIC.begin(), STATE_MAGIC.end(), state.begin());
  write32(state.data() + 8, IRFQ_INFINITE_NATIVE_STATE_SCHEMA_VERSION_V2);
  write32(state.data() + 12, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2);
  std::copy(profile.digest.begin(), profile.digest.end(), state.begin() + 16);
  write64(state.data() + 48, epoch);
  write64(state.data() + 64, static_cast<std::uint64_t>(creationTaiNs));
  write64(state.data() + 72, static_cast<std::uint64_t>(creationUtcNs));
  write64(state.data() + 80, static_cast<std::uint64_t>(creationTaiNs));
  write64(state.data() + 88, static_cast<std::uint64_t>(creationUtcNs));
  write32(state.data() + 128, IRFQ_INFINITE_SEQUENCE_VALUE_V2);
  write64(state.data() + 132, 1);
  write32(state.data() + 140, IRFQ_INFINITE_SEQUENCE_VALUE_V2);
  write64(state.data() + 144, 1);
  write64(state.data() + 180, SESSION_FLAG_ENABLED);
  write32(state.data() + 188, profile.heartbeatMode == 1 ? profile.configuredHeartbeat : 0);
  write32(state.data() + 284, 10);
  return state;
}

bool pairEitherZeroOrPositive(std::int64_t tai, std::int64_t utc) noexcept {
  return (tai == 0 && utc == 0) || (tai > 0 && utc > 0);
}

bool validSequence(std::uint32_t state, std::uint64_t value) noexcept {
  return (state == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && value > 0 && value < IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2)
         || (state == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2 && value == 0);
}

std::uint64_t nonallocatingRecoveryClassificationScratch(std::uint32_t state, std::uint64_t value) {
  if (!validSequence(state, value)) {
    throw std::invalid_argument("Recovery classification sequence");
  }
  return state == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2
             ? static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 1
             : value;
}

bool validRangeTriple(std::uint64_t begin, std::uint64_t end, std::uint64_t cursor, bool active) noexcept {
  if (!active) {
    return begin == 0 && end == 0 && cursor == 0;
  }
  return begin > 0 && begin <= cursor && cursor < end
         && end <= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2);
}

bool validNativeState(
    const irfq_infinite_slice_v2 &state,
    const Profile &profile,
    std::uint64_t expectedEpoch,
    std::uint64_t expectedRevision) noexcept {
  if (state.length != IRFQ_INFINITE_NATIVE_STATE_BYTES_V2 || state.data == nullptr
      || !std::equal(STATE_MAGIC.begin(), STATE_MAGIC.end(), state.data) || read32(state.data + 8) != 1
      || read32(state.data + 12) != IRFQ_INFINITE_NATIVE_STATE_BYTES_V2
      || !std::equal(profile.digest.begin(), profile.digest.end(), state.data + 16)
      || read64(state.data + 48) != expectedEpoch || read64(state.data + 56) != expectedRevision
      || expectedRevision == 0) {
    return false;
  }
  const auto creationTai = readI64(state.data + 64);
  const auto creationUtc = readI64(state.data + 72);
  const auto evaluatedTai = readI64(state.data + 80);
  const auto evaluatedUtc = readI64(state.data + 88);
  const auto sentTai = readI64(state.data + 96);
  const auto sentUtc = readI64(state.data + 104);
  const auto receivedTai = readI64(state.data + 112);
  const auto receivedUtc = readI64(state.data + 120);
  const auto senderState = read32(state.data + 128);
  const auto senderValue = read64(state.data + 132);
  const auto targetState = read32(state.data + 140);
  const auto targetValue = read64(state.data + 144);
  const auto venueFrontier = read64(state.data + 152);
  const auto peerFrontier = read64(state.data + 160);
  const auto peerPresence = read32(state.data + 168);
  const auto peerValue = read64(state.data + 172);
  const auto flags = read64(state.data + 180);
  const auto heartbeat = read32(state.data + 188);
  const auto testRequestCount = read32(state.data + 192);
  const auto gapBegin = read64(state.data + 196);
  const auto gapEnd = read64(state.data + 204);
  const auto gapCursor = read64(state.data + 212);
  const auto recoveryKind = read32(state.data + 220);
  const auto recoveryPhase = read32(state.data + 224);
  const auto recoveryBegin = read64(state.data + 228);
  const auto recoveryEnd = read64(state.data + 236);
  const auto recoveryCursor = read64(state.data + 244);
  const auto senderApplicationVersion = read32(state.data + 284);
  const auto targetApplicationVersion = read32(state.data + 288);
  const auto continuation = read32(state.data + 292);
  const auto blockMode = read32(state.data + 296);
  const auto continuationCursor = read64(state.data + 300);
  const auto reason = read32(state.data + 308);
  constexpr std::uint64_t receivedLogon = UINT64_C(1) << 1;
  constexpr std::uint64_t sentLogon = UINT64_C(1) << 2;
  constexpr std::uint64_t receivedLogout = UINT64_C(1) << 3;
  constexpr std::uint64_t sentLogout = UINT64_C(1) << 4;
  constexpr std::uint64_t receivedReset = UINT64_C(1) << 5;
  constexpr std::uint64_t sentReset = UINT64_C(1) << 6;
  constexpr std::uint64_t profileNegotiated = UINT64_C(1) << 7;
  constexpr std::uint64_t pendingDisconnect = UINT64_C(1) << 8;
  constexpr std::uint64_t attached = SESSION_FLAG_ENABLED | receivedLogon | sentLogon | profileNegotiated;
  constexpr std::uint64_t attachedReset = attached | receivedReset | sentReset;
  const bool recoveryActive = recoveryKind != RECOVERY_NONE;
  const bool sentPresent = sentTai != 0;
  const bool receivedPresent = receivedTai != 0;
  const bool hasReceivedLogon = (flags & receivedLogon) != 0;
  const bool hasSentLogon = (flags & sentLogon) != 0;
  const bool hasReceivedLogout = (flags & receivedLogout) != 0;
  const bool hasSentLogout = (flags & sentLogout) != 0;
  const bool hasReceivedReset = (flags & receivedReset) != 0;
  const bool hasSentReset = (flags & sentReset) != 0;
  const bool negotiated = (flags & profileNegotiated) != 0;
  const bool pending = (flags & pendingDisconnect) != 0;
  std::int64_t boundary = 0;
  if (creationTai <= 0 || creationUtc <= 0 || evaluatedTai <= 0 || evaluatedUtc <= 0 || evaluatedTai < creationTai
      || evaluatedUtc < creationUtc || !pairEitherZeroOrPositive(sentTai, sentUtc)
      || !pairEitherZeroOrPositive(receivedTai, receivedUtc) || !validSequence(senderState, senderValue)
      || (sentPresent
          && (sentTai < creationTai || sentTai > evaluatedTai || sentUtc < creationUtc || sentUtc > evaluatedUtc))
      || (receivedPresent
          && (receivedTai < creationTai || receivedTai > evaluatedTai || receivedUtc < creationUtc
              || receivedUtc > evaluatedUtc))
      || !validSequence(targetState, targetValue)
      || (senderState == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && peerFrontier >= senderValue)
      || (targetState == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && venueFrontier >= targetValue)
      || peerFrontier >= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2)
      || venueFrontier >= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) || peerPresence > 1
      || (peerPresence == 0) != (peerValue == 0) || (flags & ~SESSION_FLAGS_MASK) != 0
      || (flags & SESSION_FLAG_ENABLED) == 0 || !validRangeTriple(gapBegin, gapEnd, gapCursor, gapBegin != 0)
      || !validRangeTriple(recoveryBegin, recoveryEnd, recoveryCursor, recoveryActive) || senderApplicationVersion != 10
      || (targetApplicationVersion != 0 && targetApplicationVersion != 10) || continuation > CONTINUATION_READ_RESULT
      || blockMode > IRFQ_INFINITE_APPLICATION_BLOCK_SEMANTIC_REPLAY_V2
      || reason > IRFQ_INFINITE_REASON_LOGOUT_TIMEOUT_V2 || recoveryKind > RECOVERY_LOGON_789
      || testRequestCount > static_cast<std::uint32_t>(std::numeric_limits<int>::max())
      || (profile.scheduleMode == 2 && !scheduledBoundary(profile, creationUtc, boundary))) {
    return false;
  }
  if (hasReceivedLogon != hasSentLogon || negotiated != (hasReceivedLogon && hasSentLogon)
      || (hasReceivedReset && !hasReceivedLogon) || (hasSentReset && !hasSentLogon)
      || (negotiated && (hasReceivedReset != hasSentReset)) || (hasReceivedLogout && !hasSentLogout)
      || ((hasReceivedLogout || hasSentLogout) && !negotiated) || (hasReceivedLogout && !pending)
      || targetApplicationVersion != (negotiated ? 10U : 0U)
      || (testRequestCount != 0
          && (!negotiated || hasReceivedLogout || hasSentLogout || pending || !sentPresent || !receivedPresent))
      || ((hasSentLogon || hasSentLogout || hasSentReset) && !sentPresent)
      || ((hasReceivedLogon || hasReceivedLogout || hasReceivedReset) && !receivedPresent)
      || (reason != IRFQ_INFINITE_REASON_NONE_V2) != pending
      || (reason == IRFQ_INFINITE_REASON_PEER_LOGOUT_V2 && !hasReceivedLogout)
      || (reason == IRFQ_INFINITE_REASON_VENUE_LOGOUT_V2 && !hasSentLogout)
      || (reason == IRFQ_INFINITE_REASON_LOGOUT_TIMEOUT_V2 && (!hasSentLogout || hasReceivedLogout))
      || (hasReceivedLogout && reason != IRFQ_INFINITE_REASON_PEER_LOGOUT_V2
          && reason != IRFQ_INFINITE_REASON_VENUE_LOGOUT_V2)) {
    return false;
  }
  const bool attachedPeerPrefix = recoveryKind == RECOVERY_LOGON_789 && recoveryPhase == RECOVERY_PHASE_PEER_PREFIX
                                  && flags == SESSION_FLAG_ENABLED && continuation == CONTINUATION_RESEND
                                  && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
                                  && continuationCursor == recoveryCursor && targetApplicationVersion == 0;
  const bool heartbeatAttached = negotiated || attachedPeerPrefix;
  if ((profile.heartbeatMode == 1 && heartbeat != profile.configuredHeartbeat)
      || (profile.heartbeatMode == 2
          && (heartbeatAttached ? heartbeat < profile.minimumHeartbeat || heartbeat > profile.maximumHeartbeat
                                : heartbeat != 0))) {
    return false;
  }
  if (!recoveryActive) {
    const bool validContinuation
        = (continuation == CONTINUATION_NONE && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
           && continuationCursor == 0)
          || (continuation == CONTINUATION_QUEUED_INBOUND && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
              && gapBegin != 0 && gapCursor < gapEnd && continuationCursor == gapCursor)
          || (continuation == CONTINUATION_APPLICATION_BLOCK
              && (blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_ORIGINAL_V2
                  || blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_SEMANTIC_REPLAY_V2)
              && continuationCursor > 0)
          || (continuation == CONTINUATION_READ_RESULT && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
              && continuationCursor > 0);
    return recoveryPhase == RECOVERY_PHASE_NONE && !nonzero(state.data + 252, 32) && peerPresence == 0 && peerValue == 0
           && validContinuation;
  }
  if (!nonzero(state.data + 252, 32) || testRequestCount != 0 || pending || hasReceivedLogout || hasSentLogout) {
    return false;
  }
  const bool detached = flags == SESSION_FLAG_ENABLED && continuation == CONTINUATION_NONE
                        && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2 && continuationCursor == 0
                        && targetApplicationVersion == 0;
  const bool attachedResend = (flags == attached || flags == attachedReset) && continuation == CONTINUATION_RESEND
                              && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
                              && continuationCursor == recoveryCursor && targetApplicationVersion == 10;
  const bool attachedNoContinuation = flags == attached && continuation == CONTINUATION_NONE
                                      && blockMode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2 && continuationCursor == 0
                                      && targetApplicationVersion == 10;
  if (recoveryKind == RECOVERY_RESEND_REQUEST) {
    return recoveryPhase == RECOVERY_PHASE_STORED_RANGE && peerPresence == 0 && peerValue == 0
           && (detached || attachedResend
               || (attachedNoContinuation
                   && (senderState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2
                       || (senderState == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && senderValue > 1))));
  }
  if (peerPresence != 1 || peerValue == 0 || senderState != IRFQ_INFINITE_SEQUENCE_VALUE_V2
      || targetState != IRFQ_INFINITE_SEQUENCE_VALUE_V2) {
    return false;
  }
  if (recoveryPhase == RECOVERY_PHASE_PEER_PREFIX) {
    return (detached || attachedPeerPrefix) && recoveryEnd == peerValue && peerValue <= senderValue
           && (peerValue == senderValue
               || senderValue <= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 2);
  }
  if (recoveryPhase == RECOVERY_PHASE_LOGON_RESPONSE) {
    return (detached || attachedNoContinuation) && recoveryBegin + 1 == recoveryEnd && recoveryCursor == recoveryBegin
           && peerValue < recoveryBegin
           && recoveryBegin <= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 2
           && senderValue == recoveryEnd;
  }
  if (recoveryPhase == RECOVERY_PHASE_STORED_RANGE) {
    return (detached || (flags == attached && attachedResend)) && recoveryBegin == peerValue
           && recoveryEnd <= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 2
           && recoveryEnd + 1 == senderValue;
  }
  if (recoveryPhase == RECOVERY_PHASE_FINAL_GAP_FILL) {
    return (detached || (flags == attached && attachedResend)) && recoveryBegin + 1 == recoveryEnd
           && recoveryCursor == recoveryBegin
           && recoveryBegin <= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 2
           && recoveryEnd == senderValue && peerValue < recoveryBegin;
  }
  return false;
}

bool validScanCursor(const irfq_infinite_slice_v2 &input, const irfq_infinite_scan_cursor_v2 &cursor) noexcept {
  if (cursor.stage > IRFQ_INFINITE_SCAN_BODY_V2 || cursor.body_length_has_digit > IRFQ_INFINITE_YES_V2
      || cursor.scan_offset > input.length || cursor.checksum_begin > input.length) {
    return false;
  }
  if (cursor.scan_offset == 0 && cursor.body_length == 0 && cursor.checksum_begin == 0
      && cursor.stage == IRFQ_INFINITE_SCAN_BEGIN_STRING_V2 && cursor.body_length_has_digit == IRFQ_INFINITE_NO_V2) {
    return true;
  }
  const auto matchesAt = [&input, &cursor](std::uint64_t length) {
    if (length > input.length) {
      return false;
    }
    FIX::InfiniteDeclaredFrameCursor derived{};
    std::size_t complete = 0;
    const auto result = FIX::scanInfiniteDeclaredFrame(
        reinterpret_cast<const char *>(input.data),
        static_cast<std::size_t>(length),
        derived,
        complete);
    return result == FIX::InfiniteDeclaredFrameScanResult::NeedMore && derived.frameStart == 0
           && derived.scanOffset == cursor.scan_offset && derived.bodyLength == cursor.body_length
           && derived.checksumBegin == cursor.checksum_begin && derived.stage == cursor.stage
           && derived.bodyLengthHasDigit == (cursor.body_length_has_digit != 0);
  };
  return matchesAt(cursor.scan_offset) || matchesAt(cursor.scan_offset + 1) || matchesAt(cursor.scan_offset + 2)
         || matchesAt(cursor.scan_offset + 3);
}

bool validPrepareKind(std::uint32_t kind) noexcept {
  return kind >= IRFQ_INFINITE_PREPARE_REGISTERED_INBOUND_V2 && kind <= IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2;
}

bool validStage(std::uint32_t stage) noexcept {
  return stage >= IRFQ_INFINITE_STAGE_HEAD_V2 && stage <= IRFQ_INFINITE_STAGE_EVENT_V2;
}

bool validEvent(std::uint32_t event) noexcept {
  return event >= IRFQ_INFINITE_EVENT_INBOUND_FRAME_V2 && event <= IRFQ_INFINITE_EVENT_ADVANCE_PROCESSING_FRONTIER_V2;
}

#ifdef IRFQ_INFINITE_TEST_SUPPORT
struct ScrubObservationState {
  bool enabled{false};
  std::array<std::uint32_t, 4> counts{};
};

thread_local ScrubObservationState scrubObservation;

template <typename T>
auto retainedBusinessRejectRefIdIsZero(const T &value, int) noexcept
    -> decltype(value.businessRejectRefId.data(), bool{}) {
  return allZeroBytes(value.businessRejectRefId.data(), value.businessRejectRefId.size());
}

template <typename T> bool retainedBusinessRejectRefIdIsZero(const T &, long) noexcept { return true; }

template <typename T>
auto scrubRetainedBusinessRejectRefId(T &value, int) noexcept -> decltype(value.businessRejectRefId.data(), void()) {
  scrubBytes(value.businessRejectRefId.data(), value.businessRejectRefId.size());
}

template <typename T> void scrubRetainedBusinessRejectRefId(T &, long) noexcept {}

template <typename T>
constexpr auto retainsBusinessRejectRefId(int) noexcept -> decltype((void)&T::businessRejectRefId, bool{}) {
  return true;
}

template <typename T> constexpr bool retainsBusinessRejectRefId(long) noexcept { return false; }
#endif
} // namespace

struct PendingPlan {
  irfq_infinite_prepare_id_v2 id{};
  std::uint32_t step{0};
  irfq_infinite_prepare_kind_v2 kind{0};
  irfq_infinite_stage_v2 stage{0};
  irfq_infinite_event_v2 event{0};
  std::array<std::uint8_t, 32> eventIdentity{};
  std::uint64_t baseEpoch{0};
  std::uint64_t baseRevision{0};
  std::uint64_t resultEpoch{0};
  std::uint64_t resultRevision{0};
  std::array<std::uint8_t, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2> state{};
  std::array<std::uint8_t, 32> stateDigest{};
  std::vector<std::uint8_t> output;
  std::vector<irfq_infinite_declarative_action_v2> actions;
  irfq_infinite_status_v2 pendingStatus{IRFQ_INFINITE_STATUS_READY_V2};
  std::uint64_t subjectSequence{0};
  std::uint64_t classifiedSequence{0};
  std::array<std::uint8_t, 32> subject{};
  std::string msgType;
  irfq_infinite_input_source_v2 inputSource{IRFQ_INFINITE_INPUT_NONE_V2};
  std::uint32_t inputItemIndex{0};
  std::uint64_t inputOffset{0};
  std::uint64_t inputLength{0};
  std::uint64_t sourceLength{0};
  std::array<std::uint8_t, 32> reborrowDigest{};
  std::array<std::uint8_t, 32> contentDigest{};
  std::array<std::uint8_t, 32> eventSubject{};
  std::array<std::uint8_t, 32> frameDigest{};
  std::array<std::uint8_t, 32> queueRowSubject{};
  std::uint64_t storeBegin{0};
  std::uint64_t storeEnd{0};
  bool applicationDispatch{false};
  bool materialized{false};

  void scrub() noexcept {
    scrubBytes(&id, sizeof(id));
    scrubBytes(&step, sizeof(step));
    scrubBytes(&kind, sizeof(kind));
    scrubBytes(&stage, sizeof(stage));
    scrubBytes(&event, sizeof(event));
    scrubBytes(eventIdentity.data(), eventIdentity.size());
    scrubBytes(&baseEpoch, sizeof(baseEpoch));
    scrubBytes(&baseRevision, sizeof(baseRevision));
    scrubBytes(&resultEpoch, sizeof(resultEpoch));
    scrubBytes(&resultRevision, sizeof(resultRevision));
    scrubBytes(state.data(), state.size());
    scrubBytes(stateDigest.data(), stateDigest.size());
    scrubBytes(output.data(), output.size());
    scrubBytes(actions.data(), actions.size() * sizeof(actions.front()));
    scrubBytes(&pendingStatus, sizeof(pendingStatus));
    scrubBytes(&subjectSequence, sizeof(subjectSequence));
    scrubBytes(&classifiedSequence, sizeof(classifiedSequence));
    scrubBytes(subject.data(), subject.size());
    scrubBytes(msgType.data(), msgType.size());
    scrubBytes(&inputSource, sizeof(inputSource));
    scrubBytes(&inputItemIndex, sizeof(inputItemIndex));
    scrubBytes(&inputOffset, sizeof(inputOffset));
    scrubBytes(&inputLength, sizeof(inputLength));
    scrubBytes(&sourceLength, sizeof(sourceLength));
    scrubBytes(reborrowDigest.data(), reborrowDigest.size());
    scrubBytes(contentDigest.data(), contentDigest.size());
    scrubBytes(eventSubject.data(), eventSubject.size());
    scrubBytes(frameDigest.data(), frameDigest.size());
    scrubBytes(queueRowSubject.data(), queueRowSubject.size());
    scrubBytes(&storeBegin, sizeof(storeBegin));
    scrubBytes(&storeEnd, sizeof(storeEnd));
    scrubBytes(&applicationDispatch, sizeof(applicationDispatch));
    scrubBytes(&materialized, sizeof(materialized));
  }

#ifdef IRFQ_INFINITE_TEST_SUPPORT
  bool scrubbed() const noexcept {
    return allZeroBytes(&id, sizeof(id)) && allZeroBytes(&step, sizeof(step)) && allZeroBytes(&kind, sizeof(kind))
           && allZeroBytes(&stage, sizeof(stage)) && allZeroBytes(&event, sizeof(event))
           && allZeroBytes(eventIdentity.data(), eventIdentity.size()) && allZeroBytes(&baseEpoch, sizeof(baseEpoch))
           && allZeroBytes(&baseRevision, sizeof(baseRevision)) && allZeroBytes(&resultEpoch, sizeof(resultEpoch))
           && allZeroBytes(&resultRevision, sizeof(resultRevision)) && allZeroBytes(state.data(), state.size())
           && allZeroBytes(stateDigest.data(), stateDigest.size()) && allZeroBytes(output.data(), output.size())
           && allZeroBytes(actions.data(), actions.size() * sizeof(actions.front()))
           && allZeroBytes(&pendingStatus, sizeof(pendingStatus))
           && allZeroBytes(&subjectSequence, sizeof(subjectSequence))
           && allZeroBytes(&classifiedSequence, sizeof(classifiedSequence))
           && allZeroBytes(subject.data(), subject.size()) && allZeroBytes(msgType.data(), msgType.size())
           && retainedBusinessRejectRefIdIsZero(*this, 0) && allZeroBytes(&inputSource, sizeof(inputSource))
           && allZeroBytes(&inputItemIndex, sizeof(inputItemIndex)) && allZeroBytes(&inputOffset, sizeof(inputOffset))
           && allZeroBytes(&inputLength, sizeof(inputLength)) && allZeroBytes(&sourceLength, sizeof(sourceLength))
           && allZeroBytes(reborrowDigest.data(), reborrowDigest.size())
           && allZeroBytes(contentDigest.data(), contentDigest.size())
           && allZeroBytes(eventSubject.data(), eventSubject.size())
           && allZeroBytes(frameDigest.data(), frameDigest.size())
           && allZeroBytes(queueRowSubject.data(), queueRowSubject.size())
           && allZeroBytes(&storeBegin, sizeof(storeBegin)) && allZeroBytes(&storeEnd, sizeof(storeEnd))
           && allZeroBytes(&applicationDispatch, sizeof(applicationDispatch))
           && allZeroBytes(&materialized, sizeof(materialized));
  }
#endif

  ~PendingPlan() noexcept {
    scrub();
#ifdef IRFQ_INFINITE_TEST_SUPPORT
    if (scrubObservation.enabled) {
      ++scrubObservation.counts[0];
      scrubObservation.counts[1] += scrubbed() ? 1 : 0;
    }
#endif
  }
};

struct irfq_infinite_session_v2 {
  Profile profile;
  FIX::InfiniteSessionStaticProfile staticProfile;
  FIX::DataDictionaryProvider dictionaries;
  std::array<std::uint8_t, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2> state{};
  std::uint64_t epoch{0};
  std::uint64_t revision{0};
  std::uint64_t identity{0};
  std::uint64_t nextPlan{1};
  std::unique_ptr<PendingPlan> pending;
  bool terminal{false};

  void scrub() noexcept {
    pending.reset();
    scrubBytes(state.data(), state.size());
  }

  ~irfq_infinite_session_v2() noexcept {
    scrub();
#ifdef IRFQ_INFINITE_TEST_SUPPORT
    if (scrubObservation.enabled) {
      ++scrubObservation.counts[2];
      scrubObservation.counts[3] += !pending && allZeroBytes(state.data(), state.size()) ? 1 : 0;
    }
#endif
  }
};

namespace {
FIX::InfiniteSessionStaticProfile staticProfile(const Profile &profile) {
  return {
      profile.venueSubId,
      profile.venueLocationId,
      profile.participantSubId,
      profile.participantLocationId,
      profile.qualifier,
      profile.defaultCustomApplicationVersion,
      profile.scheduleMode,
      profile.schedule,
      profile.heartbeatMode,
      profile.configuredHeartbeat,
      profile.minimumHeartbeat,
      profile.maximumHeartbeat,
      profile.timestampPrecision,
      profile.maximumLatency,
      profile.sendRedundantResendRequests,
      profile.checkCompId,
      profile.checkLatency,
      profile.resetOnLogon,
      profile.resetOnLogout,
      profile.resetOnDisconnect,
      profile.refreshOnLogon,
      profile.persistMessages,
      profile.validateLengthAndChecksum,
      profile.sendNextExpectedMsgSeqNum};
}

std::unique_ptr<irfq_infinite_session_v2> makeInfiniteSession(
    Profile profile,
    const irfq_infinite_slice_v2 &nativeState,
    std::uint64_t epoch,
    std::uint64_t revision,
    std::int64_t creationTaiNs,
    std::int64_t creationUtcNs,
    const FIX::DataDictionaryProvider &dictionaries) {
  auto session = std::make_unique<irfq_infinite_session_v2>();
  session->profile = std::move(profile);
  session->staticProfile = staticProfile(session->profile);
  session->dictionaries = dictionaries;
  session->epoch = epoch;
  session->revision = revision;
  if (nativeState.length == 0) {
    session->state = freshState(session->profile, epoch, creationTaiNs, creationUtcNs);
  } else {
    std::copy_n(nativeState.data, session->state.size(), session->state.begin());
  }
  static std::atomic<std::uint64_t> nextIdentity{1};
  session->identity = nextIdentity.fetch_add(1, std::memory_order_relaxed);
  if (session->identity == 0) {
    return nullptr;
  }
  return session;
}

void writeSenderSuccessor(
    std::array<std::uint8_t, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2> &state,
    std::uint64_t successor) {
  if (successor == static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2)) {
    write32(state.data() + 128, IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2);
    write64(state.data() + 132, 0);
  } else if (successor > 0 && successor < static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2)) {
    write32(state.data() + 128, IRFQ_INFINITE_SEQUENCE_VALUE_V2);
    write64(state.data() + 132, successor);
  } else {
    throw std::length_error("Sender successor");
  }
}

bool copyMessageType(
    const std::string &source,
    std::uint32_t &length,
    std::uint8_t (&destination)[IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2]) noexcept {
  if (source.empty() || source.size() > std::size(destination)
      || !std::all_of(source.begin(), source.end(), [](unsigned char byte) { return byte >= 0x21 && byte <= 0x7e; })) {
    return false;
  }
  std::fill(std::begin(destination), std::end(destination), std::uint8_t{0});
  length = static_cast<std::uint32_t>(source.size());
  std::copy(source.begin(), source.end(), destination);
  return true;
}

struct PrepareOutputView {
  irfq_infinite_buffer_v2 state{};
  irfq_infinite_buffer_v2 output{};
  irfq_infinite_declarative_action_v2 *actions{nullptr};
  std::uint32_t actionCapacity{0};
};

template <typename Request>
irfq_infinite_status_v2 validatePrepareEnvelope(
    const Request *request,
    irfq_infinite_prepare_response_v2 *response,
    PrepareOutputView &view) noexcept {
  const auto status = validateEnvelopeBeforeClear(request, response);
  if (status != IRFQ_INFINITE_STATUS_OK_V2) {
    return status;
  }
  view = {response->native_state, response->output, response->actions, response->action_capacity};
  clearResponse(response);
  return IRFQ_INFINITE_STATUS_OK_V2;
}

bool validPrepareOutput(
    const irfq_infinite_prepare_request_v2 &request,
    const irfq_infinite_prepare_response_v2 &response,
    const PrepareOutputView &view) noexcept {
  if (view.state.length != 0 || view.state.capacity != IRFQ_INFINITE_NATIVE_STATE_BYTES_V2 || view.state.data == nullptr
      || view.output.length != 0 || view.output.capacity > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2
      || (view.output.capacity != 0 && view.output.data == nullptr)
      || view.actionCapacity > IRFQ_INFINITE_MAX_ACTIONS_V2 || (view.actionCapacity != 0 && view.actions == nullptr)
      || (view.actionCapacity != 0 && !aligned(view.actions))
      || (view.actionCapacity == 0 && view.actions != nullptr)) {
    return false;
  }
  Range requestRange;
  Range responseRange;
  Range payloadRange;
  Range stateRange;
  Range outputRange;
  Range actionRange;
  if (!range(&request, sizeof(request), requestRange) || !range(&response, sizeof(response), responseRange)
      || !sliceRange(request.payload, IRFQ_INFINITE_MAX_PREPARE_PAYLOAD_BYTES_V2, payloadRange)
      || !range(view.state.data, view.state.capacity, stateRange)
      || !range(view.output.data, view.output.capacity, outputRange)
      || !range(
          view.actions,
          static_cast<std::uint64_t>(view.actionCapacity) * sizeof(irfq_infinite_declarative_action_v2),
          actionRange)) {
    return false;
  }
  const std::array<Range, 6> all{requestRange, responseRange, payloadRange, stateRange, outputRange, actionRange};
  for (std::size_t left = 0; left < all.size(); ++left) {
    for (std::size_t right = left + 1; right < all.size(); ++right) {
      if (overlaps(all[left], all[right])) {
        return false;
      }
    }
  }
  return true;
}

bool validResumeOutput(
    const irfq_infinite_resume_request_v2 &request,
    const irfq_infinite_prepare_response_v2 &response,
    const PrepareOutputView &view) noexcept {
  if (view.state.length != 0 || view.state.capacity != IRFQ_INFINITE_NATIVE_STATE_BYTES_V2 || view.state.data == nullptr
      || view.output.length != 0 || view.output.capacity > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2
      || (view.output.capacity != 0 && view.output.data == nullptr)
      || view.actionCapacity > IRFQ_INFINITE_MAX_ACTIONS_V2 || (view.actionCapacity != 0 && view.actions == nullptr)
      || (view.actionCapacity != 0 && !aligned(view.actions)) || (view.actionCapacity == 0 && view.actions != nullptr)
      || (request.store_row_count != 0 && !aligned(request.store_rows))) {
    return false;
  }
  Range requestRange;
  Range responseRange;
  Range sourceRange;
  Range stateRange;
  Range outputRange;
  Range actionRange;
  Range rowRange;
  Range dispositionRange;
  if (!range(&request, sizeof(request), requestRange) || !range(&response, sizeof(response), responseRange)
      || !sliceRange(request.input_source_bytes, IRFQ_INFINITE_MAX_STORE_RANGE_BYTES_V2, sourceRange)
      || !sliceRange(
          request.gateway_inbound_disposition_id,
          IRFQ_INFINITE_MAX_GATEWAY_INBOUND_DISPOSITION_ID_BYTES_V2,
          dispositionRange)
      || !range(view.state.data, view.state.capacity, stateRange)
      || !range(view.output.data, view.output.capacity, outputRange)
      || !range(
          view.actions,
          static_cast<std::uint64_t>(view.actionCapacity) * sizeof(irfq_infinite_declarative_action_v2),
          actionRange)
      || !range(
          request.store_rows,
          static_cast<std::uint64_t>(request.store_row_count) * sizeof(irfq_infinite_store_row_v2),
          rowRange)) {
    return false;
  }
  const std::array<Range, 8>
      all{requestRange, responseRange, sourceRange, dispositionRange, stateRange, outputRange, actionRange, rowRange};
  for (std::size_t left = 0; left < all.size(); ++left) {
    for (std::size_t right = left + 1; right < all.size(); ++right) {
      if (overlaps(all[left], all[right])) {
        return false;
      }
    }
  }
  return true;
}

irfq_infinite_status_v2 describePlan(
    PendingPlan &plan,
    const Profile &profile,
    const PrepareOutputView &view,
    irfq_infinite_prepare_response_v2 *response) noexcept {
  const auto fail = [response](irfq_infinite_status_v2 status) noexcept {
    clearResponse(response);
    return publish(response, status);
  };
  response->prepare_id = plan.id;
  response->step = plan.step;
  response->kind = plan.kind;
  response->stage = plan.stage;
  response->event = plan.event;
  std::copy(plan.eventIdentity.begin(), plan.eventIdentity.end(), response->event_identity_sha256);
  response->base_epoch = plan.baseEpoch;
  response->base_revision = plan.baseRevision;
  if (plan.pendingStatus == IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2) {
    response->store_range_begin = plan.storeBegin;
    response->store_range_end_exclusive = plan.storeEnd;
    return publish(response, plan.pendingStatus);
  }
  if (plan.pendingStatus == IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2
      || plan.pendingStatus == IRFQ_INFINITE_STATUS_NEED_EPOCH_RESET_DECISION_V2) {
    response->subject_sequence = plan.subjectSequence;
    std::copy(plan.subject.begin(), plan.subject.end(), response->subject_sha256);
    if (plan.pendingStatus == IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2
        && !copyMessageType(plan.msgType, response->msg_type_length, response->msg_type)) {
      return fail(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    response->input_source = plan.inputSource;
    response->input_item_index = plan.inputItemIndex;
    response->input_offset = plan.inputOffset;
    response->input_length = plan.inputLength;
    return publish(response, plan.pendingStatus);
  }
  if (view.output.capacity < plan.output.size()) {
    response->required_output_capacity = plan.output.size();
    return publish(response, IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2);
  }
  if (view.actionCapacity < plan.actions.size()) {
    return fail(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
  }
  const irfq_infinite_slice_v2 state{plan.state.data(), plan.state.size()};
  if (plan.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 || plan.actions.size() > IRFQ_INFINITE_MAX_ACTIONS_V2
      || !validNativeState(state, profile, plan.resultEpoch, plan.resultRevision)
      || std::any_of(plan.actions.begin(), plan.actions.end(), [](const auto &action) {
           return action.msg_type_length > IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2
                  || (action.kind == IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2
                      && action.disposition == IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2
                      && action.reason_code == IRFQ_INFINITE_REASON_NONE_V2)
                  || (action.msg_type_length != 0
                      && !std::all_of(action.msg_type, action.msg_type + action.msg_type_length, [](std::uint8_t byte) {
                           return byte >= 0x21 && byte <= 0x7e;
                         }));
         })) {
    return fail(IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
  response->result_epoch = plan.resultEpoch;
  response->result_revision = plan.resultRevision;
  response->native_state = view.state;
  response->output = view.output;
  response->actions = view.actions;
  response->action_capacity = view.actionCapacity;
  std::copy(plan.state.begin(), plan.state.end(), response->native_state.data);
  response->native_state.length = plan.state.size();
  std::copy(plan.output.begin(), plan.output.end(), response->output.data);
  response->output.length = plan.output.size();
  std::copy(plan.actions.begin(), plan.actions.end(), response->actions);
  response->action_count = plan.actions.size();
  response->output_frame_count
      = static_cast<std::uint32_t>(std::count_if(plan.actions.begin(), plan.actions.end(), [](const auto &action) {
          return action.kind == IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
        }));
  std::copy(plan.stateDigest.begin(), plan.stateDigest.end(), response->native_state_sha256);
  response->has_more
      = read32(plan.state.data() + 292) == CONTINUATION_NONE ? IRFQ_INFINITE_NO_V2 : IRFQ_INFINITE_YES_V2;
  plan.materialized = true;
  return publish(response, IRFQ_INFINITE_STATUS_READY_V2);
}

std::uint32_t preserveCompletedLogoutReason(
    const std::array<std::uint8_t, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2> &baseState,
    std::uint32_t candidateReason) noexcept {
  if ((read64(baseState.data() + 180) & UINT64_C(8)) != 0) {
    const auto baseReason = read32(baseState.data() + 308);
    if (baseReason == IRFQ_INFINITE_REASON_PEER_LOGOUT_V2 || baseReason == IRFQ_INFINITE_REASON_VENUE_LOGOUT_V2) {
      return baseReason;
    }
  }
  return candidateReason;
}

std::unique_ptr<PendingPlan> adminOutputPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request,
    const FIX::InfiniteHeartbeatPlan &output,
    char msgType,
    std::uint32_t testRequestCount,
    std::uint32_t disconnectReason) {
  const auto senderSequence = read64(session.state.data() + 132);
  const auto &wire = output.output;
  if (wire.empty() || wire.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2) {
    throw std::length_error("Admin output");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
  writeSenderSuccessor(plan->state, output.nextSenderSequence);
  const auto effectiveDisconnectReason = disconnectReason != IRFQ_INFINITE_REASON_NONE_V2
                                             ? preserveCompletedLogoutReason(session.state, disconnectReason)
                                             : IRFQ_INFINITE_REASON_NONE_V2;
  const bool sentLogout = msgType == '5';
  write32(
      plan->state.data() + 192,
      sentLogout || effectiveDisconnectReason != IRFQ_INFINITE_REASON_NONE_V2 ? 0 : testRequestCount);
  if (sentLogout) {
    write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(16));
  }
  if (effectiveDisconnectReason != IRFQ_INFINITE_REASON_NONE_V2) {
    write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(256));
    write32(plan->state.data() + 308, effectiveDisconnectReason);
  }
  plan->output.assign(wire.begin(), wire.end());
  irfq_infinite_declarative_action_v2 action{};
  action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
  action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
  action.msg_type_length = 1;
  action.msg_type[0] = static_cast<std::uint8_t>(msgType);
  action.sequence_begin = senderSequence;
  action.sequence_end_exclusive = senderSequence + 1;
  action.output_length = plan->output.size();
  Sha256 wireSha;
  wireSha.update(plan->output.data(), plan->output.size());
  const auto wireDigest = wireSha.finish();
  std::copy(wireDigest.begin(), wireDigest.end(), action.binding_sha256);
  plan->actions.push_back(action);
  if (effectiveDisconnectReason != IRFQ_INFINITE_REASON_NONE_V2) {
    irfq_infinite_declarative_action_v2 disconnect{};
    disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
    disconnect.reason_code = effectiveDisconnectReason;
    plan->actions.push_back(disconnect);
  }
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

bool attachedSession(const irfq_infinite_session_v2 &session) noexcept {
  constexpr std::uint64_t attached = UINT64_C(1) | UINT64_C(2) | UINT64_C(4) | UINT64_C(128);
  const auto senderSequence = read64(session.state.data() + 132);
  return (read64(session.state.data() + 180) & attached) == attached
         && read32(session.state.data() + 128) == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && senderSequence != 0
         && senderSequence < static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2);
}

bool attachedForAdmin(const irfq_infinite_session_v2 &session) noexcept {
  return attachedSession(session) && read32(session.state.data() + 220) == RECOVERY_NONE;
}

struct ApplicationUnit {
  std::uint32_t index{0};
  std::string msgType;
  std::string body;
};

std::vector<ApplicationUnit> applicationBatch(
    const std::uint8_t *bytes,
    std::size_t length,
    std::uint32_t &total,
    std::uint32_t &first) {
  if (length < 16 || read32(bytes) != 1) {
    throw std::invalid_argument("Application batch header");
  }
  total = read32(bytes + 4);
  first = read32(bytes + 8);
  const auto count = read32(bytes + 12);
  if (total == 0 || total > IRFQ_INFINITE_MAX_APPLICATION_UNITS_V2 || count == 0 || first >= total
      || count > total - first) {
    throw std::invalid_argument("Application batch range");
  }
  std::vector<ApplicationUnit> result;
  result.reserve(count);
  std::size_t offset = 16;
  for (std::uint32_t relative = 0; relative < count; ++relative) {
    if (length - offset < 44) {
      throw std::invalid_argument("Application row header");
    }
    const auto index = read32(bytes + offset);
    const auto msgTypeLength = read32(bytes + offset + 4);
    const auto bodyLength = read32(bytes + offset + 8);
    if (index != first + relative || msgTypeLength == 0 || msgTypeLength > IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2
        || bodyLength == 0 || bodyLength > IRFQ_INFINITE_MAX_FRAME_BYTES_V2 || msgTypeLength > length - offset - 44
        || bodyLength > length - offset - 44 - msgTypeLength) {
      throw std::invalid_argument("Application row bounds");
    }
    const auto *msgType = bytes + offset + 44;
    const auto *body = msgType + msgTypeLength;
    if (!std::all_of(msgType, msgType + msgTypeLength, [](std::uint8_t byte) {
          return byte >= 0x21 && byte <= 0x7e;
        })) {
      throw std::invalid_argument("Application MsgType");
    }
    Sha256 bodySha;
    bodySha.update(body, bodyLength);
    const auto digest = bodySha.finish();
    if (!std::equal(digest.begin(), digest.end(), bytes + offset + 12)) {
      throw std::invalid_argument("Application body digest");
    }
    result.push_back(
        {index,
         std::string(reinterpret_cast<const char *>(msgType), msgTypeLength),
         std::string(reinterpret_cast<const char *>(body), bodyLength)});
    offset += 44 + msgTypeLength + bodyLength;
  }
  if (offset != length) {
    throw std::invalid_argument("Application batch trailing bytes");
  }
  return result;
}

std::unique_ptr<PendingPlan> applicationPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  std::size_t offset = 32;
  const bool original = request.kind == IRFQ_INFINITE_PREPARE_AUTHORIZED_APPLICATION_V2
                        && request.stage == IRFQ_INFINITE_STAGE_EVENT_V2
                        && request.event == IRFQ_INFINITE_EVENT_ORIGINAL_APPLICATION_V2
                        && request.application_block_mode == IRFQ_INFINITE_APPLICATION_BLOCK_ORIGINAL_V2;
  const bool replay = request.kind == IRFQ_INFINITE_PREPARE_AUTHORIZED_APPLICATION_V2
                      && request.stage == IRFQ_INFINITE_STAGE_EVENT_V2
                      && request.event == IRFQ_INFINITE_EVENT_APPLICATION_REPLAY_BEGIN_V2
                      && request.application_block_mode == IRFQ_INFINITE_APPLICATION_BLOCK_SEMANTIC_REPLAY_V2;
  const bool read = request.kind == IRFQ_INFINITE_PREPARE_AUTHORIZED_APPLICATION_V2
                    && request.stage == IRFQ_INFINITE_STAGE_READ_R2_V2
                    && request.event == IRFQ_INFINITE_EVENT_READ_RESULT_BEGIN_V2
                    && request.application_block_mode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2;
  const auto continuation = read32(session.state.data() + 292);
  const bool continueApplication = request.kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2
                                   && request.stage == IRFQ_INFINITE_STAGE_EVENT_V2
                                   && request.event == IRFQ_INFINITE_EVENT_CONTINUE_APPLICATION_BLOCK_V2
                                   && continuation == CONTINUATION_APPLICATION_BLOCK
                                   && request.application_block_mode == read32(session.state.data() + 296);
  const bool continueRead = request.kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2
                            && request.stage == IRFQ_INFINITE_STAGE_READ_R2_V2
                            && request.event == IRFQ_INFINITE_EVENT_CONTINUE_READ_RESULT_V2
                            && request.application_block_mode == IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
                            && continuation == CONTINUATION_READ_RESULT;
  const auto sessionFlags = read64(session.state.data() + 180);
  const auto recoveryKind = read32(session.state.data() + 220);
  const auto targetApplicationVersion = read32(session.state.data() + 288);
  const bool detachedDrainAllowed = sessionFlags == SESSION_FLAG_ENABLED && targetApplicationVersion == 0
                                    && recoveryKind == RECOVERY_NONE && (read || continueApplication || continueRead);
  if ((!attachedForAdmin(session) && !detachedDrainAllowed)
      || read32(session.state.data() + 128) != IRFQ_INFINITE_SEQUENCE_VALUE_V2) {
    throw std::invalid_argument("Application session state");
  }
  if ((original || replay || read) && continuation != CONTINUATION_NONE) {
    throw std::invalid_argument("Application continuation active");
  }
  if (!original && !replay && !read && !continueApplication && !continueRead) {
    throw std::invalid_argument("Application event");
  }
  if (replay) {
    if (request.payload.length < offset + 32 || !nonzero(request.payload.data + offset, 32)) {
      throw std::invalid_argument("Replay source digest");
    }
    offset += 32;
  } else if (read || continueRead) {
    if (request.payload.length < offset + 64 || !nonzero(request.payload.data + offset, 32)
        || !nonzero(request.payload.data + offset + 32, 32)) {
      throw std::invalid_argument("Read source digests");
    }
    offset += 64;
  }
  if (request.payload.length < offset + 4) {
    throw std::invalid_argument("Application block kind");
  }
  const auto blockKind = read32(request.payload.data + offset);
  if (blockKind < 1 || blockKind > 2) {
    throw std::invalid_argument("Application block kind");
  }
  offset += 4;
  std::uint32_t total = 0;
  std::uint32_t first = 0;
  const auto units = applicationBatch(
      request.payload.data + offset,
      static_cast<std::size_t>(request.payload.length - offset),
      total,
      first);
  if ((original || replay || read) && (first != 0 || units.size() != total)) {
    throw std::invalid_argument("Initial application block");
  }
  if ((continueApplication || continueRead) && first != read64(session.state.data() + 300)) {
    throw std::invalid_argument("Application continuation cursor");
  }
  if ((blockKind == 1 && (total != 1 || units.size() != 1))
      || (blockKind == 2 && std::any_of(units.begin(), units.end(), [total](const auto &unit) {
            return unit.index + 1 == total ? unit.msgType != "UAH0" : unit.msgType != "R";
          }))) {
    throw std::invalid_argument("Application block shape");
  }
  const auto semantic = replay
                        || (continueApplication
                            && request.application_block_mode == IRFQ_INFINITE_APPLICATION_BLOCK_SEMANTIC_REPLAY_V2);
  const auto renderMode
      = semantic ? FIX::InfiniteApplicationRenderMode::SemanticReplay : FIX::InfiniteApplicationRenderMode::Original;
  const auto sender = read64(session.state.data() + 132);
  if (units.size() > static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - sender) {
    throw DeclaredLimit{};
  }
  std::vector<FIX::InfiniteHeartbeatPlan> rendered;
  rendered.reserve(units.size());
  std::uint64_t maximumSum = 0;
  auto sequence = sender;
  const auto storedHeartbeat = read32(session.state.data() + 188);
  const auto renderHeartbeat = storedHeartbeat != 0 ? storedHeartbeat : session.profile.minimumHeartbeat;
  const auto renderTarget = nonallocatingRecoveryClassificationScratch(
      read32(session.state.data() + 140),
      read64(session.state.data() + 144));
  for (const auto &unit : units) {
    auto output = FIX::InfiniteSessionPlanner::application(
        session.profile.beginString,
        session.profile.venueCompId,
        session.profile.participantCompId,
        renderHeartbeat,
        sequence,
        renderTarget,
        request.now_utc_ns,
        unit.msgType,
        unit.body,
        renderMode,
        read64(session.state.data() + 152),
        session.dictionaries,
        session.staticProfile);
    if (output.maximumWireSize > IRFQ_INFINITE_MAX_FRAME_BYTES_V2
        || maximumSum > IRFQ_INFINITE_MAX_APPLICATION_WIRE_BYTES_V2 - output.maximumWireSize) {
      throw DeclaredLimit{};
    }
    maximumSum += output.maximumWireSize;
    sequence = output.nextSenderSequence;
    rendered.push_back(std::move(output));
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  std::uint64_t outputOffset = 0;
  std::size_t emitted = 0;
  for (; emitted < rendered.size(); ++emitted) {
    const auto &wire = rendered[emitted].output;
    if (wire.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 - outputOffset) {
      break;
    }
    plan->output.insert(plan->output.end(), wire.begin(), wire.end());
    irfq_infinite_declarative_action_v2 action{};
    action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
    action.output_class
        = semantic ? IRFQ_INFINITE_OUTPUT_SEMANTIC_REPLAY_V2 : IRFQ_INFINITE_OUTPUT_ORIGINAL_APPLICATION_V2;
    if (!copyMessageType(units[emitted].msgType, action.msg_type_length, action.msg_type)) {
      throw std::invalid_argument("Application action MsgType");
    }
    action.sequence_begin = sender + emitted;
    action.sequence_end_exclusive = action.sequence_begin + 1;
    action.output_offset = outputOffset;
    action.output_length = wire.size();
    Sha256 outputSha;
    outputSha.update(reinterpret_cast<const std::uint8_t *>(wire.data()), wire.size());
    const auto digest = outputSha.finish();
    std::copy(digest.begin(), digest.end(), action.binding_sha256);
    plan->actions.push_back(action);
    outputOffset += wire.size();
  }
  if (emitted == 0) {
    throw std::logic_error("Application prefix empty");
  }
  write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
  writeSenderSuccessor(plan->state, rendered[emitted - 1].nextSenderSequence);
  const auto successorCursor = static_cast<std::uint64_t>(first) + emitted;
  if (successorCursor < total) {
    write32(plan->state.data() + 292, read || continueRead ? CONTINUATION_READ_RESULT : CONTINUATION_APPLICATION_BLOCK);
    write32(
        plan->state.data() + 296,
        read || continueRead ? IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2 : request.application_block_mode);
    write64(plan->state.data() + 300, successorCursor);
  } else {
    write32(plan->state.data() + 292, CONTINUATION_NONE);
    write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
    write64(plan->state.data() + 300, 0);
  }
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::array<std::uint8_t, 32> applicationDecisionSubject(
    const irfq_infinite_session_v2 &session,
    std::uint32_t kind,
    std::uint32_t stage,
    std::uint32_t event,
    std::uint64_t epoch,
    std::uint64_t revision,
    const std::array<std::uint8_t, 32> &eventSubject,
    std::uint64_t sequence,
    std::uint32_t inputSource,
    std::uint32_t itemIndex,
    std::uint64_t inputOffset,
    std::uint64_t inputLength,
    const std::string &msgType,
    const std::array<std::uint8_t, 32> &contentDigest) {
  Sha256 sha;
  sha.update(reinterpret_cast<const std::uint8_t *>(DECISION_SUBJECT_DOMAIN), sizeof(DECISION_SUBJECT_DOMAIN) - 1);
  const std::uint8_t zero = 0;
  sha.update(&zero, 1);
  sha.update(session.profile.binding.data(), session.profile.binding.size());
  std::array<std::uint8_t, 80> fields{};
  write32(fields.data(), kind);
  write32(fields.data() + 4, stage);
  write32(fields.data() + 8, event);
  write64(fields.data() + 12, epoch);
  write64(fields.data() + 20, revision);
  std::copy(eventSubject.begin(), eventSubject.end(), fields.data() + 28);
  write64(fields.data() + 60, sequence);
  write32(fields.data() + 68, inputSource);
  write32(fields.data() + 72, itemIndex);
  sha.update(fields.data(), 76);
  std::array<std::uint8_t, 20> descriptor{};
  write64(descriptor.data(), inputOffset);
  write64(descriptor.data() + 8, inputLength);
  write32(descriptor.data() + 16, static_cast<std::uint32_t>(msgType.size()));
  sha.update(descriptor.data(), descriptor.size());
  sha.update(reinterpret_cast<const std::uint8_t *>(msgType.data()), msgType.size());
  sha.update(contentDigest.data(), contentDigest.size());
  return sha.finish();
}

std::unique_ptr<PendingPlan> queuedInboundPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto begin = read64(session.state.data() + 196);
  const auto end = read64(session.state.data() + 204);
  const auto cursor = read64(session.state.data() + 212);
  if (!attachedForAdmin(session) || request.payload.length != 56
      || read32(session.state.data() + 292) != CONTINUATION_QUEUED_INBOUND
      || read32(session.state.data() + 296) != IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
      || read64(session.state.data() + 300) != cursor || begin == 0 || cursor < begin || cursor >= end
      || cursor != read64(session.state.data() + 144) || read64(request.payload.data + 32) != begin
      || read64(request.payload.data + 40) != end || read64(request.payload.data + 48) != cursor
      || cursor == UINT64_MAX) {
    throw std::invalid_argument("Queued continuation");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  std::copy_n(request.payload.data, plan->eventSubject.size(), plan->eventSubject.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2;
  plan->storeBegin = cursor;
  plan->storeEnd = cursor + 1;
  return plan;
}

std::unique_ptr<PendingPlan> continueResendPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto recoveryKind = read32(session.state.data() + 220);
  const auto recoveryPhase = read32(session.state.data() + 224);
  const auto begin = read64(session.state.data() + 228);
  const auto end = read64(session.state.data() + 236);
  const auto cursor = read64(session.state.data() + 244);
  const bool peerPrefix = recoveryKind == RECOVERY_LOGON_789 && recoveryPhase == RECOVERY_PHASE_PEER_PREFIX;
  const bool logonResponse = recoveryKind == RECOVERY_LOGON_789 && recoveryPhase == RECOVERY_PHASE_LOGON_RESPONSE;
  const bool storedRange = recoveryPhase == RECOVERY_PHASE_STORED_RANGE
                           && (recoveryKind == RECOVERY_RESEND_REQUEST || recoveryKind == RECOVERY_LOGON_789);
  const bool finalGapFill = recoveryKind == RECOVERY_LOGON_789 && recoveryPhase == RECOVERY_PHASE_FINAL_GAP_FILL;
  const auto flags = read64(session.state.data() + 180);
  const bool directResponseBarrier = recoveryKind == RECOVERY_RESEND_REQUEST && flags == UINT64_C(135)
                                     && read32(session.state.data() + 292) == CONTINUATION_NONE;
  const bool attached = peerPrefix
                            ? flags == SESSION_FLAG_ENABLED && read32(session.state.data() + 292) == CONTINUATION_RESEND
                        : recoveryKind == RECOVERY_RESEND_REQUEST ? (flags == UINT64_C(135) || flags == UINT64_C(231))
                                                                  : flags == UINT64_C(135);
  const bool continuationRequired = !logonResponse && !directResponseBarrier;
  if (!attached || request.payload.length != 56
      || (read32(session.state.data() + 292) != CONTINUATION_RESEND && continuationRequired)
      || read32(session.state.data() + 296) != IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2
      || (continuationRequired && read64(session.state.data() + 300) != cursor)
      || (!continuationRequired
          && (read32(session.state.data() + 292) != CONTINUATION_NONE || read64(session.state.data() + 300) != 0))
      || (!peerPrefix && !logonResponse && !storedRange && !finalGapFill) || begin == 0 || cursor < begin
      || cursor >= end || read64(request.payload.data + 32) != begin || read64(request.payload.data + 40) != end
      || read64(request.payload.data + 48) != cursor) {
    throw std::invalid_argument("Resend continuation");
  }
  if (directResponseBarrier
      && (request.next_original_state != read32(session.state.data() + 128)
          || request.next_original_value != read64(session.state.data() + 132))) {
    throw std::invalid_argument("Direct Logon response handoff");
  }
  if (!directResponseBarrier && recoveryKind == RECOVERY_RESEND_REQUEST
      && request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && request.next_original_value < cursor) {
    throw std::invalid_argument("Held ResendRequest");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  if (directResponseBarrier) {
    write32(plan->state.data() + 292, CONTINUATION_RESEND);
    write64(plan->state.data() + 300, cursor);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (peerPrefix) {
    if (request.next_original_state != IRFQ_INFINITE_SEQUENCE_VALUE_V2 || request.next_original_value <= cursor
        || request.next_original_value > end
        || request.next_original_value - cursor > IRFQ_INFINITE_MAX_STORE_ITEMS_V2) {
      throw std::invalid_argument("FNR1 cursor");
    }
    if (request.next_original_value < end) {
      write64(plan->state.data() + 244, request.next_original_value);
      write64(plan->state.data() + 300, request.next_original_value);
    } else {
      const auto senderSequence = read64(session.state.data() + 132);
      const auto response = FIX::InfiniteSessionPlanner::logon(
          session.profile.beginString,
          session.profile.venueCompId,
          session.profile.participantCompId,
          read32(session.state.data() + 188),
          senderSequence,
          read64(session.state.data() + 144),
          request.now_utc_ns,
          read64(session.state.data() + 152),
          &session.dictionaries,
          &session.staticProfile);
      if (response.output.empty() || response.nextSenderSequence != senderSequence + 1) {
        throw std::logic_error("FNR1 Logon response");
      }
      plan->output.assign(response.output.begin(), response.output.end());
      write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
      write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
      writeSenderSuccessor(plan->state, response.nextSenderSequence);
      write64(plan->state.data() + 180, UINT64_C(135));
      write32(plan->state.data() + 288, 10);
      write32(plan->state.data() + 292, CONTINUATION_NONE);
      write64(plan->state.data() + 300, 0);
      if (end == senderSequence) {
        write32(plan->state.data() + 168, 0);
        write64(plan->state.data() + 172, 0);
        std::fill(plan->state.begin() + 220, plan->state.begin() + 284, std::uint8_t{0});
      } else {
        write32(plan->state.data() + 224, RECOVERY_PHASE_LOGON_RESPONSE);
        write64(plan->state.data() + 228, senderSequence);
        write64(plan->state.data() + 236, senderSequence + 1);
        write64(plan->state.data() + 244, senderSequence);
      }
      irfq_infinite_declarative_action_v2 action{};
      action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
      action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
      action.msg_type_length = 1;
      action.msg_type[0] = 'A';
      action.sequence_begin = senderSequence;
      action.sequence_end_exclusive = senderSequence + 1;
      action.output_length = plan->output.size();
      Sha256 outputSha;
      outputSha.update(plan->output.data(), plan->output.size());
      const auto outputDigest = outputSha.finish();
      std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
      plan->actions.push_back(action);
    }
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (logonResponse) {
    const auto responseSequence = begin;
    const auto peer = read64(session.state.data() + 172);
    if (request.next_original_state != IRFQ_INFINITE_SEQUENCE_VALUE_V2
        || request.next_original_value != responseSequence + 1 || peer == 0 || peer >= responseSequence) {
      throw std::invalid_argument("Logon response handoff");
    }
    write32(plan->state.data() + 224, RECOVERY_PHASE_STORED_RANGE);
    write64(plan->state.data() + 228, peer);
    write64(plan->state.data() + 236, responseSequence);
    write64(plan->state.data() + 244, peer);
    write32(plan->state.data() + 292, CONTINUATION_RESEND);
    write64(plan->state.data() + 300, peer);
    plan->storeBegin = peer;
    plan->storeEnd = std::min(responseSequence, peer + IRFQ_INFINITE_MAX_STORE_ITEMS_V2);
    plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2;
    return plan;
  }
  plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2;
  plan->storeBegin = cursor;
  plan->storeEnd = std::min(end, cursor + IRFQ_INFINITE_MAX_STORE_ITEMS_V2);
  return plan;
}

std::unique_ptr<PendingPlan> adminHeartbeatPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto testRequestIdLength = read32(request.payload.data + 32);
  if (!attachedForAdmin(session) || request.payload.length != 36 + testRequestIdLength
      || testRequestIdLength > IRFQ_INFINITE_MAX_TEST_REQUEST_ID_BYTES_V2) {
    throw std::invalid_argument("Heartbeat event");
  }
  const std::string testRequestId(
      reinterpret_cast<const char *>(request.payload.data + 36),
      static_cast<std::size_t>(testRequestIdLength));
  const auto output = FIX::InfiniteSessionPlanner::heartbeat(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      read64(session.state.data() + 132),
      read64(session.state.data() + 144),
      request.now_utc_ns,
      testRequestId,
      read64(session.state.data() + 152),
      &session.dictionaries,
      &session.staticProfile);
  return adminOutputPlan(
      session,
      request,
      output,
      '0',
      read32(session.state.data() + 192),
      IRFQ_INFINITE_REASON_NONE_V2);
}

std::unique_ptr<PendingPlan> storedRetransmitPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto storeClass = read32(request.payload.data + 32);
  const auto frameLength = read32(request.payload.data + 36);
  if (frameLength > IRFQ_INFINITE_MAX_FRAME_BYTES_V2) {
    throw DeclaredLimit{};
  }
  const auto recoveryKind = read32(session.state.data() + 220);
  const bool logonResponseRetry = recoveryKind == RECOVERY_LOGON_789
                                  && read32(session.state.data() + 224) == RECOVERY_PHASE_LOGON_RESPONSE
                                  && read64(session.state.data() + 180) == UINT64_C(135);
  const bool directResponseRetry = recoveryKind == RECOVERY_RESEND_REQUEST
                                   && read32(session.state.data() + 224) == RECOVERY_PHASE_STORED_RANGE
                                   && read64(session.state.data() + 180) == UINT64_C(135)
                                   && read32(session.state.data() + 292) == CONTINUATION_NONE;
  std::uint64_t expectedResponseSequence = 0;
  if (logonResponseRetry) {
    expectedResponseSequence = read64(session.state.data() + 228);
  } else if (directResponseRetry) {
    const auto senderState = read32(session.state.data() + 128);
    const auto senderValue = read64(session.state.data() + 132);
    if (senderState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2) {
      expectedResponseSequence = static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 1;
    } else if (senderState == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && senderValue > 1) {
      expectedResponseSequence = senderValue - 1;
    } else {
      throw std::invalid_argument("Stored Logon response predecessor");
    }
  }
  const bool responseRetry = logonResponseRetry || directResponseRetry;
  if ((!attachedForAdmin(session) && !responseRetry) || request.payload.length < 72 || frameLength == 0
      || request.payload.length != 72 + frameLength
      || (storeClass != IRFQ_INFINITE_STORE_CLASS_MANDATORY_APPLICATION_V2
          && storeClass != IRFQ_INFINITE_STORE_CLASS_AH0_RESULT_BLOCK_V2
          && storeClass != IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2)) {
    throw std::invalid_argument("Stored retransmit event");
  }
  const auto *frameBytes = request.payload.data + 72;
  Sha256 frameSha;
  frameSha.update(frameBytes, frameLength);
  const auto frameDigest = frameSha.finish();
  if (!std::equal(frameDigest.begin(), frameDigest.end(), request.payload.data + 40)) {
    throw std::invalid_argument("Stored retransmit digest");
  }
  const auto retained = FIX::InfiniteSessionPlanner::storedFrame(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      nonallocatingRecoveryClassificationScratch(
          read32(session.state.data() + 128),
          read64(session.state.data() + 132)),
      nonallocatingRecoveryClassificationScratch(
          read32(session.state.data() + 140),
          read64(session.state.data() + 144)),
      request.now_utc_ns,
      read64(session.state.data() + 152),
      std::string(reinterpret_cast<const char *>(frameBytes), frameLength),
      session.dictionaries,
      session.staticProfile);
  const bool classCompatible
      = (storeClass == IRFQ_INFINITE_STORE_CLASS_MANDATORY_APPLICATION_V2 && retained.application)
        || (storeClass == IRFQ_INFINITE_STORE_CLASS_AH0_RESULT_BLOCK_V2 && retained.application
            && (retained.msgType == "R" || retained.msgType == "UAH0"))
        || (storeClass == IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2 && retained.admin);
  if (retained.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2) {
    throw DeclaredLimit{};
  }
  if (!classCompatible || retained.output.empty()
      || (responseRetry
          && (storeClass != IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2 || !retained.admin || retained.msgType != "A"
              || retained.sequence != expectedResponseSequence))) {
    throw std::invalid_argument("Stored retransmit class");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
  plan->output.assign(retained.output.begin(), retained.output.end());
  irfq_infinite_declarative_action_v2 action{};
  action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
  action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_RETRANSMIT_V2;
  if (!copyMessageType(retained.msgType, action.msg_type_length, action.msg_type)) {
    throw std::invalid_argument("Stored retransmit MsgType");
  }
  action.sequence_begin = retained.sequence;
  action.sequence_end_exclusive = retained.sequence + 1;
  action.output_length = plan->output.size();
  Sha256 outputSha;
  outputSha.update(plan->output.data(), plan->output.size());
  const auto outputDigest = outputSha.finish();
  std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
  plan->actions.push_back(action);
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::unique_ptr<PendingPlan> adminTestRequestPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto testRequestCount = read32(session.state.data() + 192);
  if (!attachedForAdmin(session) || request.payload.length != 32
      || testRequestCount >= static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
    throw std::invalid_argument("TestRequest event");
  }
  const auto output = FIX::InfiniteSessionPlanner::testRequest(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      read64(session.state.data() + 132),
      read64(session.state.data() + 144),
      request.now_utc_ns,
      read64(session.state.data() + 152),
      &session.dictionaries,
      &session.staticProfile);
  return adminOutputPlan(session, request, output, '1', testRequestCount + 1, IRFQ_INFINITE_REASON_NONE_V2);
}

std::unique_ptr<PendingPlan> adminRejectPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto refSequence = read64(request.payload.data + 32);
  const auto refTag = read32(request.payload.data + 40);
  const auto rejectReason = read32(request.payload.data + 44);
  const auto refMsgTypeLength = read32(request.payload.data + 48);
  if (!attachedForAdmin(session) || refSequence == 0
      || refSequence >= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2)
      || refTag > static_cast<std::uint32_t>(std::numeric_limits<int>::max())
      || (rejectReason > 18 && rejectReason != 99) || refMsgTypeLength > IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2
      || request.payload.length != 52 + refMsgTypeLength
      || !std::all_of(request.payload.data + 52, request.payload.data + 52 + refMsgTypeLength, [](std::uint8_t byte) {
           return byte >= 0x21 && byte <= 0x7e;
         })) {
    throw std::invalid_argument("Reject event");
  }
  const std::string refMsgType(
      reinterpret_cast<const char *>(request.payload.data + 52),
      static_cast<std::size_t>(refMsgTypeLength));
  const auto output = FIX::InfiniteSessionPlanner::reject(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      read64(session.state.data() + 132),
      read64(session.state.data() + 144),
      request.now_utc_ns,
      refSequence,
      refTag,
      rejectReason,
      refMsgType,
      read64(session.state.data() + 152),
      &session.dictionaries,
      &session.staticProfile);
  return adminOutputPlan(
      session,
      request,
      output,
      '3',
      read32(session.state.data() + 192),
      IRFQ_INFINITE_REASON_NONE_V2);
}

bool hasProhibitedCredentialOrEncryption(const std::uint8_t *bytes, std::size_t length) noexcept {
  if (bytes == nullptr || length == 0) {
    return false;
  }
  bool prohibitedCredential = false;
  bool isLogon = false;
  bool invalidEncryptMethod = false;
  std::size_t encryptMethodCount = 0;
  std::size_t position = 0;
  while (position < length) {
    std::size_t fieldEnd = position;
    while (fieldEnd < length && bytes[fieldEnd] != 0x01) {
      ++fieldEnd;
    }
    std::size_t separator = position;
    while (separator < fieldEnd && bytes[separator] != '=') {
      ++separator;
    }
    if (separator > position && separator < fieldEnd) {
      bool digits = true;
      std::uint64_t tag = 0;
      for (std::size_t cursor = position; cursor < separator; ++cursor) {
        const auto ch = bytes[cursor];
        if (ch < '0' || ch > '9') {
          digits = false;
          break;
        }
        if (tag <= 100000) {
          tag = tag * 10 + static_cast<std::uint64_t>(ch - '0');
        }
      }
      if (digits) {
        const auto valueBegin = separator + 1;
        const auto valueLength = fieldEnd - valueBegin;
        if (tag == 553 || tag == 554) {
          prohibitedCredential = true;
        } else if (tag == 35) {
          if (valueLength == 1 && bytes[valueBegin] == 'A') {
            isLogon = true;
          }
        } else if (tag == 98) {
          ++encryptMethodCount;
          if (valueLength != 1 || bytes[valueBegin] != '0') {
            invalidEncryptMethod = true;
          }
        }
      }
      scrubBytes(&tag, sizeof(tag));
    }
    position = fieldEnd < length ? fieldEnd + 1 : length;
  }
  const bool prohibited = prohibitedCredential || (isLogon && (invalidEncryptMethod || encryptMethodCount > 1));
  scrubBytes(&prohibitedCredential, sizeof(prohibitedCredential));
  scrubBytes(&isLogon, sizeof(isLogon));
  scrubBytes(&invalidEncryptMethod, sizeof(invalidEncryptMethod));
  scrubBytes(&encryptMethodCount, sizeof(encryptMethodCount));
  return prohibited;
}

std::unique_ptr<PendingPlan> registeredInboundPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto frameLength = read32(request.payload.data + 32);
  const auto sessionFlags = read64(session.state.data() + 180);
  const auto recoveryKind = read32(session.state.data() + 220);
  const auto recoveryPhase = read32(session.state.data() + 224);
  const auto continuation = read32(session.state.data() + 292);
  const bool recoveryActive = recoveryKind != RECOVERY_NONE;
  const bool detached = sessionFlags == SESSION_FLAG_ENABLED
                        && (!recoveryActive ? (continuation != CONTINUATION_APPLICATION_BLOCK
                                               && continuation != CONTINUATION_READ_RESULT)
                                            : continuation == CONTINUATION_NONE);
  const auto senderState = read32(session.state.data() + 128);
  const bool senderExhausted = senderState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2;
  const auto senderSequence
      = nonallocatingRecoveryClassificationScratch(senderState, read64(session.state.data() + 132));
  const auto targetState = read32(session.state.data() + 140);
  const bool targetExhausted = targetState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2;
  const auto targetSequence
      = nonallocatingRecoveryClassificationScratch(targetState, read64(session.state.data() + 144));
  constexpr std::uint64_t attached = UINT64_C(135);
  const bool heldAttached = (sessionFlags & attached) == attached;
  if (request.payload.length < 68 || frameLength == 0 || frameLength > IRFQ_INFINITE_MAX_FRAME_BYTES_V2
      || request.payload.length != 68 + frameLength || (!heldAttached && !detached)) {
    throw std::invalid_argument("Inbound event");
  }
  const auto *frameBytes = request.payload.data + 68;
  Sha256 sha;
  sha.update(frameBytes, frameLength);
  const auto frameDigest = sha.finish();
  if (!std::equal(frameDigest.begin(), frameDigest.end(), request.payload.data + 36)) {
    throw std::invalid_argument("Inbound frame digest");
  }
  FIX::InfiniteDeclaredFrameCursor cursor{};
  std::size_t complete = 0;
  if (FIX::scanInfiniteDeclaredFrame(reinterpret_cast<const char *>(frameBytes), frameLength, cursor, complete)
          != FIX::InfiniteDeclaredFrameScanResult::Ready
      || complete != frameLength) {
    throw std::invalid_argument("Inbound complete frame");
  }
  if (hasProhibitedCredentialOrEncryption(frameBytes, frameLength)) {
    throw ProhibitedCredentialOrEncryption{};
  }
  const std::string wire(reinterpret_cast<const char *>(frameBytes), frameLength);
  const auto inbound = FIX::InfiniteSessionPlanner::inbound(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      senderSequence,
      targetSequence,
      readI64(session.state.data() + 72),
      request.now_utc_ns,
      readI64(session.state.data() + 104) == 0 ? readI64(session.state.data() + 72)
                                               : readI64(session.state.data() + 104),
      readI64(session.state.data() + 120) == 0 ? readI64(session.state.data() + 72)
                                               : readI64(session.state.data() + 120),
      sessionFlags,
      read32(session.state.data() + 192),
      read64(session.state.data() + 152),
      wire,
      session.dictionaries,
      staticProfile(session.profile));
  const bool rejectedAttachedSessionWindow = heldAttached && inbound.msgType != "A" && inbound.identified
                                             && inbound.sequenceValid && inbound.sequenceFieldsValid
                                             && inbound.identityMatches && inbound.timeMatches
                                             && inbound.dictionaryValid && !inbound.sessionTimeMatches;
  if ((!inbound.admin && !inbound.application && inbound.identityMatches && inbound.timeMatches
       && inbound.outputs.empty() && !rejectedAttachedSessionWindow)
      || (inbound.admin && inbound.application) || inbound.outputs.size() != inbound.outputMsgTypes.size()
      || inbound.outputs.size() != inbound.outputSequences.size()) {
    throw std::invalid_argument("Inbound classification");
  }
  const bool validResetLogon = inbound.resetLogon && inbound.admin && !inbound.application && inbound.msgType == "A"
                               && inbound.identified && inbound.sequenceValid && inbound.sequenceFieldsValid
                               && inbound.identityMatches && inbound.timeMatches && inbound.dictionaryValid
                               && inbound.logonProfileValid && !inbound.nextExpectedInvalid && inbound.outputs.empty()
                               && !inbound.disconnected && inbound.nextSenderSequence == senderSequence
                               && inbound.nextTargetSequence == targetSequence;
  const bool ordinaryLogonHeader = inbound.admin && !inbound.application && inbound.msgType == "A"
                                   && !inbound.resetLogon && inbound.identified && inbound.sequenceValid
                                   && inbound.sequenceFieldsValid && inbound.sequence == targetSequence
                                   && inbound.identityMatches && inbound.timeMatches && inbound.dictionaryValid
                                   && inbound.logonProfileValid && !inbound.nextExpectedInvalid;
  const bool authenticatedOrdinaryLogon = ordinaryLogonHeader && inbound.sessionTimeMatches && inbound.logonTimeMatches;
  const bool rejectedLogonWindow = ordinaryLogonHeader && (!inbound.sessionTimeMatches || !inbound.logonTimeMatches);
  const bool finalTarget = targetState == IRFQ_INFINITE_SEQUENCE_VALUE_V2
                           && targetSequence == static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 1;
  const bool exactNativeOriginal
      = request.next_original_state == senderState && request.next_original_value == read64(session.state.data() + 132);
  const bool finalTargetNone = finalTarget && detached && recoveryKind == RECOVERY_NONE && authenticatedOrdinaryLogon
                               && exactNativeOriginal
                               && (!inbound.nextExpectedPresent || inbound.nextExpectedSequence <= senderSequence);
  const auto nativeSender = read64(session.state.data() + 132);
  const auto recoveryBegin = read64(session.state.data() + 228);
  const auto recoveryCursor = read64(session.state.data() + 244);
  // §5c lower-789 reattachment: B<=p<=C resumes the same direct plan at cursor min(r,p); the Rust-owned Logon
  // disposition keeps p.
  const bool directInitialResponse
      = senderState == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2
        && request.next_original_value == nativeSender
        && (!inbound.nextExpectedPresent
            || (recoveryBegin <= inbound.nextExpectedSequence && inbound.nextExpectedSequence <= nativeSender));
  const auto directPredecessor = senderExhausted ? static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 1
                                 : nativeSender > 1 ? nativeSender - 1
                                                    : 0;
  const bool directLostResponse
      = directPredecessor != 0 && request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2
        && request.next_original_value == directPredecessor && inbound.nextExpectedPresent
        && recoveryBegin <= inbound.nextExpectedSequence && inbound.nextExpectedSequence <= directPredecessor;
  // Only the additional lower-789 branch (p<C, C the supplied original) sets the cursor to min(r,p); absent 789,
  // p==N and p==C keep the saved cursor (§5c).
  const bool lowerReattachmentRewind = inbound.nextExpectedPresent
                                       && inbound.nextExpectedSequence < request.next_original_value
                                       && inbound.nextExpectedSequence < recoveryCursor;
  const bool finalTargetDirect = finalTarget && detached && recoveryKind == RECOVERY_RESEND_REQUEST
                                 && authenticatedOrdinaryLogon && (directInitialResponse || directLostResponse);
  // §5c: an exhausted sender in detached direct recovery reaches the reattachment rules below; only the predecessor
  // form with its retained response is accepted, every other shape fails closed there.
  const bool exhaustedDirectLogon
      = senderExhausted && detached && recoveryKind == RECOVERY_RESEND_REQUEST && authenticatedOrdinaryLogon;
  const auto recoveryPeer = read64(session.state.data() + 172);
  const bool exactLogonOriginal
      = request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2
        && ((recoveryPhase == RECOVERY_PHASE_PEER_PREFIX && request.next_original_value == recoveryCursor)
            || (recoveryPhase == RECOVERY_PHASE_LOGON_RESPONSE
                && (request.next_original_value == read64(session.state.data() + 228)
                    || request.next_original_value == nativeSender))
            || ((recoveryPhase == RECOVERY_PHASE_STORED_RANGE || recoveryPhase == RECOVERY_PHASE_FINAL_GAP_FILL)
                && request.next_original_value == nativeSender));
  const bool exactLogon789 = detached && recoveryKind == RECOVERY_LOGON_789 && authenticatedOrdinaryLogon
                             && inbound.nextExpectedPresent && inbound.nextExpectedSequence == recoveryPeer
                             && exactLogonOriginal;
  const bool finalTargetLogon789 = finalTarget && exactLogon789;
  const bool resetDecision
      = validResetLogon && detached && (recoveryKind == RECOVERY_NONE || recoveryKind == RECOVERY_RESEND_REQUEST);
  if ((detached && inbound.msgType != "A") || (validResetLogon && !resetDecision)
      || (!resetDecision
          && (targetExhausted || (senderExhausted && !finalTargetNone && !finalTargetDirect && !exhaustedDirectLogon)))
      || (!resetDecision && recoveryActive && !detached)
      || (finalTarget && inbound.msgType == "A" && !validResetLogon && !finalTargetNone && !finalTargetDirect
          && !finalTargetLogon789)) {
    throw std::invalid_argument("Inbound recovery admission");
  }

  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  write64(plan->state.data() + 112, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 120, static_cast<std::uint64_t>(request.now_utc_ns));
  write32(plan->state.data() + 192, inbound.testRequestCount);
  const auto expectedTarget = targetSequence;
  const auto appendOutputs = [&] {
    std::uint64_t offset = 0;
    for (std::size_t index = 0; index < inbound.outputs.size(); ++index) {
      const auto &output = inbound.outputs[index];
      if (output.empty() || output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 - offset
          || inbound.outputMsgTypes[index].empty()
          || inbound.outputMsgTypes[index].size() > IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2) {
        throw std::length_error("Inbound output");
      }
      plan->output.insert(plan->output.end(), output.begin(), output.end());
      irfq_infinite_declarative_action_v2 action{};
      action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
      action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
      if (!copyMessageType(inbound.outputMsgTypes[index], action.msg_type_length, action.msg_type)) {
        throw std::length_error("Inbound output MsgType");
      }
      action.sequence_begin = inbound.outputSequences[index];
      action.sequence_end_exclusive = inbound.outputSequences[index] + 1;
      action.output_offset = offset;
      action.output_length = output.size();
      Sha256 outputSha;
      outputSha.update(reinterpret_cast<const std::uint8_t *>(output.data()), output.size());
      const auto outputDigest = outputSha.finish();
      std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
      plan->actions.push_back(action);
      offset += output.size();
    }
    if (!inbound.outputs.empty()) {
      write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
      write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
      writeSenderSuccessor(plan->state, inbound.nextSenderSequence);
    }
    if (heldAttached
        && std::find(inbound.outputMsgTypes.begin(), inbound.outputMsgTypes.end(), "5")
               != inbound.outputMsgTypes.end()) {
      write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(16));
    }
  };
  const auto appendDisposition = [&](std::uint32_t disposition, std::uint32_t reason) {
    irfq_infinite_declarative_action_v2 action{};
    action.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
    action.disposition = disposition;
    action.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    action.sequence_begin = inbound.sequence;
    action.sequence_end_exclusive = inbound.sequence + 1;
    action.input_offset = 68;
    action.input_length = frameLength;
    std::copy_n(request.payload.data, 32, action.binding_sha256);
    action.reason_code = reason;
    plan->actions.push_back(action);
  };
  const auto appendDisconnect = [&](std::uint32_t reason) {
    irfq_infinite_declarative_action_v2 disconnect{};
    disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
    disconnect.reason_code = reason;
    plan->actions.push_back(disconnect);
  };
  const auto appendAdminOutput = [&](const FIX::InfiniteHeartbeatPlan &output, char msgType) {
    if (output.output.empty() || output.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2) {
      throw std::length_error("Inbound Logon output");
    }
    const auto offset = plan->output.size();
    plan->output.insert(plan->output.end(), output.output.begin(), output.output.end());
    irfq_infinite_declarative_action_v2 action{};
    action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
    action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
    action.msg_type_length = 1;
    action.msg_type[0] = static_cast<std::uint8_t>(msgType);
    action.sequence_begin = read64(plan->state.data() + 132);
    action.sequence_end_exclusive = action.sequence_begin + 1;
    action.output_offset = offset;
    action.output_length = output.output.size();
    Sha256 outputSha;
    outputSha.update(reinterpret_cast<const std::uint8_t *>(output.output.data()), output.output.size());
    const auto outputDigest = outputSha.finish();
    std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
    plan->actions.push_back(action);
    write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
    write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
    writeSenderSuccessor(plan->state, output.nextSenderSequence);
  };
  if (resetDecision) {
    plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_EPOCH_RESET_DECISION_V2;
    std::copy_n(request.payload.data, plan->subject.size(), plan->subject.begin());
    plan->inputSource = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    plan->inputOffset = 0;
    plan->inputLength = request.payload.length;
    plan->sourceLength = request.payload.length;
    plan->classifiedSequence = inbound.sequence;
    Sha256 reborrowSha;
    reborrowSha.update(reinterpret_cast<const std::uint8_t *>(REBORROW_DOMAIN), sizeof(REBORROW_DOMAIN) - 1);
    const std::uint8_t zero = 0;
    reborrowSha.update(&zero, 1);
    std::array<std::uint8_t, 16> reborrowFields{};
    write32(reborrowFields.data(), plan->inputSource);
    write32(reborrowFields.data() + 4, plan->inputItemIndex);
    write64(reborrowFields.data() + 8, plan->sourceLength);
    reborrowSha.update(reborrowFields.data(), reborrowFields.size());
    reborrowSha.update(request.payload.data, static_cast<std::size_t>(request.payload.length));
    plan->reborrowDigest = reborrowSha.finish();
    return plan;
  }
  if (rejectedAttachedSessionWindow) {
    const auto disconnectReason = preserveCompletedLogoutReason(session.state, IRFQ_INFINITE_REASON_SESSION_TIME_V2);
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SESSION_TIME_V2);
    appendDisconnect(disconnectReason);
    write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(256));
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 308, disconnectReason);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (rejectedLogonWindow) {
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SESSION_TIME_V2);
    appendDisconnect(IRFQ_INFINITE_REASON_SESSION_TIME_V2);
    if (!recoveryActive) {
      write32(plan->state.data() + 168, 0);
      write64(plan->state.data() + 172, 0);
    }
    write64(plan->state.data() + 180, recoveryActive ? SESSION_FLAG_ENABLED : SESSION_FLAG_ENABLED | UINT64_C(256));
    write32(plan->state.data() + 188, session.profile.heartbeatMode == 1 ? session.profile.configuredHeartbeat : 0);
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 288, 0);
    write32(
        plan->state.data() + 308,
        recoveryActive ? IRFQ_INFINITE_REASON_NONE_V2 : IRFQ_INFINITE_REASON_SESSION_TIME_V2);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (finalTargetNone) {
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SEQUENCE_V2);
    const bool emitLogout = senderState == IRFQ_INFINITE_SEQUENCE_VALUE_V2
                            && request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2;
    if (emitLogout) {
      if (inbound.outputs.size() != 1 || inbound.outputMsgTypes[0] != "5" || !inbound.disconnected
          || inbound.nextTargetSequence != targetSequence) {
        throw std::logic_error("Final-target Logout classification");
      }
      appendOutputs();
    }
    appendDisconnect(IRFQ_INFINITE_REASON_SEQUENCE_V2);
    write32(plan->state.data() + 168, 0);
    write64(plan->state.data() + 172, 0);
    write64(plan->state.data() + 180, SESSION_FLAG_ENABLED | UINT64_C(256));
    write32(plan->state.data() + 188, session.profile.heartbeatMode == 1 ? session.profile.configuredHeartbeat : 0);
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 288, 0);
    write32(plan->state.data() + 292, CONTINUATION_NONE);
    write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
    write64(plan->state.data() + 300, 0);
    write32(plan->state.data() + 308, IRFQ_INFINITE_REASON_SEQUENCE_V2);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (finalTargetDirect) {
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SEQUENCE_V2);
    const bool emitLogout = senderState == IRFQ_INFINITE_SEQUENCE_VALUE_V2
                            && request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2;
    if (emitLogout) {
      if (inbound.outputs.size() != 1 || inbound.outputMsgTypes[0] != "5" || !inbound.disconnected
          || inbound.nextTargetSequence != targetSequence) {
        throw std::logic_error("Final-target direct Logout classification");
      }
      appendOutputs();
    }
    appendDisconnect(IRFQ_INFINITE_REASON_SEQUENCE_V2);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (finalTargetLogon789) {
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SEQUENCE_V2);
    appendDisconnect(IRFQ_INFINITE_REASON_SEQUENCE_V2);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (exactLogon789) {
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2, IRFQ_INFINITE_REASON_NONE_V2);
    write32(plan->state.data() + 188, inbound.heartbeatSeconds);
    write32(plan->state.data() + 192, 0);
    if (recoveryPhase == RECOVERY_PHASE_PEER_PREFIX) {
      write64(plan->state.data() + 180, SESSION_FLAG_ENABLED);
      write32(plan->state.data() + 288, 0);
      write32(plan->state.data() + 292, CONTINUATION_RESEND);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, recoveryCursor);
    } else {
      write64(plan->state.data() + 180, UINT64_C(135));
      write32(plan->state.data() + 288, 10);
      if (recoveryPhase == RECOVERY_PHASE_LOGON_RESPONSE) {
        write32(plan->state.data() + 292, CONTINUATION_NONE);
        write64(plan->state.data() + 300, 0);
      } else {
        write32(plan->state.data() + 292, CONTINUATION_RESEND);
        write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
        write64(plan->state.data() + 300, recoveryCursor);
      }
    }
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (detached && recoveryKind == RECOVERY_RESEND_REQUEST && authenticatedOrdinaryLogon) {
    if (directInitialResponse) {
      appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2, IRFQ_INFINITE_REASON_NONE_V2);
      const auto response = FIX::InfiniteSessionPlanner::logon(
          session.profile.beginString,
          session.profile.venueCompId,
          session.profile.participantCompId,
          inbound.heartbeatSeconds,
          nativeSender,
          expectedTarget,
          request.now_utc_ns,
          read64(session.state.data() + 152),
          &session.dictionaries,
          &session.staticProfile);
      appendAdminOutput(response, 'A');
      write64(plan->state.data() + 180, UINT64_C(135));
      write32(plan->state.data() + 188, inbound.heartbeatSeconds);
      write32(plan->state.data() + 192, 0);
      write32(plan->state.data() + 288, 10);
      write32(plan->state.data() + 292, CONTINUATION_NONE);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, 0);
      if (lowerReattachmentRewind) {
        write64(plan->state.data() + 244, inbound.nextExpectedSequence);
      }
      plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
      return plan;
    }
    if (directLostResponse) {
      appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2, IRFQ_INFINITE_REASON_NONE_V2);
      write64(plan->state.data() + 180, UINT64_C(135));
      write32(plan->state.data() + 188, inbound.heartbeatSeconds);
      write32(plan->state.data() + 192, 0);
      write32(plan->state.data() + 288, 10);
      write32(plan->state.data() + 292, CONTINUATION_NONE);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, 0);
      if (lowerReattachmentRewind) {
        write64(plan->state.data() + 244, inbound.nextExpectedSequence);
      }
      plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2;
      plan->storeBegin = directPredecessor;
      plan->storeEnd = directPredecessor + 1;
      return plan;
    }
    appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SEQUENCE_V2);
    appendDisconnect(IRFQ_INFINITE_REASON_SEQUENCE_V2);
    write32(plan->state.data() + 168, 0);
    write64(plan->state.data() + 172, 0);
    write64(plan->state.data() + 180, SESSION_FLAG_ENABLED);
    write32(plan->state.data() + 188, session.profile.heartbeatMode == 1 ? session.profile.configuredHeartbeat : 0);
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 288, 0);
    write32(plan->state.data() + 292, CONTINUATION_NONE);
    write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
    write64(plan->state.data() + 300, 0);
    write32(plan->state.data() + 308, IRFQ_INFINITE_REASON_NONE_V2);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (detached && recoveryKind == RECOVERY_NONE && authenticatedOrdinaryLogon) {
    if (senderExhausted || request.next_original_state == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2) {
      appendDisposition(IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2, IRFQ_INFINITE_REASON_SEQUENCE_V2);
      appendDisconnect(IRFQ_INFINITE_REASON_SEQUENCE_V2);
      write32(plan->state.data() + 168, 0);
      write64(plan->state.data() + 172, 0);
      write64(plan->state.data() + 180, SESSION_FLAG_ENABLED | UINT64_C(256));
      write32(plan->state.data() + 188, session.profile.heartbeatMode == 1 ? session.profile.configuredHeartbeat : 0);
      write32(plan->state.data() + 192, 0);
      write32(plan->state.data() + 288, 0);
      write32(plan->state.data() + 292, CONTINUATION_NONE);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, 0);
      write32(plan->state.data() + 308, IRFQ_INFINITE_REASON_SEQUENCE_V2);
      plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
      return plan;
    }
    if (request.next_original_state != IRFQ_INFINITE_SEQUENCE_VALUE_V2) {
      throw std::invalid_argument("Logon original cursor state");
    }
    const auto original = request.next_original_value;
    const auto sender = read64(session.state.data() + 132);
    const auto peer = inbound.nextExpectedSequence;
    const auto lastLowerSender = static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 2;
    const bool reconciliation = original > sender || (!inbound.nextExpectedPresent && original != sender)
                                || (inbound.nextExpectedPresent && peer > sender)
                                || (inbound.nextExpectedPresent && peer < sender && sender > lastLowerSender);
    appendDisposition(
        reconciliation ? IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2 : IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2,
        reconciliation ? IRFQ_INFINITE_REASON_SEQUENCE_V2 : IRFQ_INFINITE_REASON_NONE_V2);
    if (reconciliation) {
      const auto logout = FIX::InfiniteSessionPlanner::logout(
          session.profile.beginString,
          session.profile.venueCompId,
          session.profile.participantCompId,
          inbound.heartbeatSeconds,
          sender,
          expectedTarget,
          request.now_utc_ns,
          "NextExpectedMsgSeqNum reconciliation",
          read64(session.state.data() + 152),
          &session.dictionaries,
          &session.staticProfile);
      appendAdminOutput(logout, '5');
      write64(plan->state.data() + 180, SESSION_FLAG_ENABLED | UINT64_C(256));
      write32(plan->state.data() + 188, session.profile.heartbeatMode == 1 ? inbound.heartbeatSeconds : 0);
      write32(plan->state.data() + 308, IRFQ_INFINITE_REASON_SEQUENCE_V2);
      irfq_infinite_declarative_action_v2 disconnect{};
      disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
      disconnect.reason_code = IRFQ_INFINITE_REASON_SEQUENCE_V2;
      plan->actions.push_back(disconnect);
      plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
      return plan;
    }
    if (inbound.nextExpectedPresent && original < peer) {
      write32(plan->state.data() + 168, 1);
      write64(plan->state.data() + 172, peer);
      write64(plan->state.data() + 180, SESSION_FLAG_ENABLED);
      write32(plan->state.data() + 188, inbound.heartbeatSeconds);
      write32(plan->state.data() + 192, 0);
      write32(plan->state.data() + 220, RECOVERY_LOGON_789);
      write32(plan->state.data() + 224, RECOVERY_PHASE_PEER_PREFIX);
      write64(plan->state.data() + 228, original);
      write64(plan->state.data() + 236, peer);
      write64(plan->state.data() + 244, original);
      std::copy_n(request.payload.data, 32, plan->state.begin() + 252);
      write32(plan->state.data() + 288, 0);
      write32(plan->state.data() + 292, CONTINUATION_RESEND);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, original);
      plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
      return plan;
    }
    const auto response = FIX::InfiniteSessionPlanner::logon(
        session.profile.beginString,
        session.profile.venueCompId,
        session.profile.participantCompId,
        inbound.heartbeatSeconds,
        sender,
        expectedTarget,
        request.now_utc_ns,
        read64(session.state.data() + 152),
        &session.dictionaries,
        &session.staticProfile);
    appendAdminOutput(response, 'A');
    write64(plan->state.data() + 180, UINT64_C(135));
    write32(plan->state.data() + 188, inbound.heartbeatSeconds);
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 288, 10);
    if (inbound.nextExpectedPresent && peer < sender) {
      write32(plan->state.data() + 168, 1);
      write64(plan->state.data() + 172, peer);
      write32(plan->state.data() + 220, RECOVERY_LOGON_789);
      write32(plan->state.data() + 224, RECOVERY_PHASE_LOGON_RESPONSE);
      write64(plan->state.data() + 228, sender);
      write64(plan->state.data() + 236, sender + 1);
      write64(plan->state.data() + 244, sender);
      std::copy_n(request.payload.data, 32, plan->state.begin() + 252);
      write32(plan->state.data() + 292, CONTINUATION_NONE);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, 0);
    } else {
      write32(plan->state.data() + 168, 0);
      write64(plan->state.data() + 172, 0);
      std::fill(plan->state.begin() + 220, plan->state.begin() + 284, std::uint8_t{0});
    }
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (senderExhausted) {
    throw std::invalid_argument("Inbound event with exhausted sender");
  }
  if (recoveryActive) {
    throw std::invalid_argument("Inbound event during recovery");
  }
  if (!inbound.identified || !inbound.sequenceValid) {
    appendOutputs();
    const auto sentLogout
        = std::find(inbound.outputMsgTypes.begin(), inbound.outputMsgTypes.end(), "5") != inbound.outputMsgTypes.end();
    const auto terminalReason = preserveCompletedLogoutReason(
        session.state,
        !inbound.identified || (inbound.identityMatches && inbound.timeMatches) ? IRFQ_INFINITE_REASON_PROTOCOL_V2
        : !inbound.identityMatches ? IRFQ_INFINITE_REASON_IDENTITY_MISMATCH_V2
                                   : IRFQ_INFINITE_REASON_LATENCY_V2);
    write64(
        plan->state.data() + 180,
        read64(plan->state.data() + 180) | UINT64_C(256) | (heldAttached && sentLogout ? UINT64_C(16) : UINT64_C(0)));
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 308, terminalReason);
    irfq_infinite_declarative_action_v2 disconnect{};
    disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
    disconnect.reason_code = terminalReason;
    plan->actions.push_back(disconnect);
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (detached && inbound.identityMatches && inbound.timeMatches && !inbound.disconnected) {
    if (!inbound.admin || inbound.application || inbound.msgType != "A" || inbound.sequence != expectedTarget
        || inbound.outputs.size() != 1 || inbound.outputMsgTypes[0] != "A" || inbound.disconnected
        || inbound.nextSenderSequence != read64(session.state.data() + 132) + 1
        || inbound.nextTargetSequence != expectedTarget + 1) {
      throw std::invalid_argument("Inbound attachment Logon");
    }
    irfq_infinite_declarative_action_v2 disposition{};
    disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
    disposition.disposition = IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2;
    disposition.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    disposition.sequence_begin = inbound.sequence;
    disposition.sequence_end_exclusive = inbound.sequence + 1;
    disposition.input_offset = 68;
    disposition.input_length = frameLength;
    std::copy_n(request.payload.data, 32, disposition.binding_sha256);
    plan->actions.push_back(disposition);
    appendOutputs();
    const auto recoveryKind = read32(plan->state.data() + 220);
    const auto recoveryPhase = read32(plan->state.data() + 224);
    const bool peerPrefix = recoveryKind == RECOVERY_LOGON_789 && recoveryPhase == RECOVERY_PHASE_PEER_PREFIX;
    write64(plan->state.data() + 180, peerPrefix ? SESSION_FLAG_ENABLED : UINT64_C(135));
    write32(plan->state.data() + 188, inbound.heartbeatSeconds);
    write32(plan->state.data() + 288, 10);
    if (recoveryKind != RECOVERY_NONE && recoveryPhase != RECOVERY_PHASE_LOGON_RESPONSE) {
      write32(plan->state.data() + 292, CONTINUATION_RESEND);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, read64(plan->state.data() + 244));
    }
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (inbound.sequence > expectedTarget && inbound.identityMatches && inbound.timeMatches && inbound.outputs.size() == 1
      && inbound.outputMsgTypes[0] == "2" && !inbound.disconnected && inbound.msgType != "A"
      && inbound.nextTargetSequence == expectedTarget) {
    if (inbound.admin && inbound.msgType != "4") {
      irfq_infinite_declarative_action_v2 queue{};
      queue.kind = IRFQ_INFINITE_ACTION_QUEUE_INSERT_V2;
      if (!copyMessageType(inbound.msgType, queue.msg_type_length, queue.msg_type)) {
        throw std::length_error("Inbound queue MsgType");
      }
      queue.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
      queue.sequence_begin = inbound.sequence;
      queue.sequence_end_exclusive = inbound.sequence + 1;
      queue.input_offset = 68;
      queue.input_length = frameLength;
      std::copy(frameDigest.begin(), frameDigest.end(), queue.binding_sha256);
      plan->actions.push_back(queue);
      write64(plan->state.data() + 196, expectedTarget);
      write64(plan->state.data() + 204, inbound.sequence + 1);
      write64(plan->state.data() + 212, expectedTarget);
      write32(plan->state.data() + 292, CONTINUATION_QUEUED_INBOUND);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, expectedTarget);
    }
    irfq_infinite_declarative_action_v2 disposition{};
    disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
    disposition.disposition = IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2;
    disposition.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    disposition.sequence_begin = inbound.sequence;
    disposition.sequence_end_exclusive = inbound.sequence + 1;
    disposition.input_offset = 68;
    disposition.input_length = frameLength;
    std::copy_n(request.payload.data, 32, disposition.binding_sha256);
    disposition.reason_code = IRFQ_INFINITE_REASON_SEQUENCE_V2;
    plan->actions.push_back(disposition);
    appendOutputs();
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (inbound.sequence < expectedTarget && inbound.identityMatches && inbound.timeMatches
      && !inbound.sameOccurrenceRedelivery) {
    irfq_infinite_declarative_action_v2 disposition{};
    disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
    disposition.disposition = IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2;
    disposition.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    disposition.sequence_begin = inbound.sequence;
    disposition.sequence_end_exclusive = inbound.sequence + 1;
    disposition.input_offset = 68;
    disposition.input_length = frameLength;
    std::copy_n(request.payload.data, 32, disposition.binding_sha256);
    disposition.reason_code
        = inbound.disconnected ? IRFQ_INFINITE_REASON_PROTOCOL_V2 : IRFQ_INFINITE_REASON_SEQUENCE_V2;
    plan->actions.push_back(disposition);
    appendOutputs();
    if (inbound.disconnected) {
      const auto sentLogout = std::find(inbound.outputMsgTypes.begin(), inbound.outputMsgTypes.end(), "5")
                              != inbound.outputMsgTypes.end();
      const auto logoutFlags = heldAttached && sentLogout ? UINT64_C(16) : UINT64_C(0);
      const auto disconnectReason = preserveCompletedLogoutReason(session.state, IRFQ_INFINITE_REASON_PROTOCOL_V2);
      write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(256) | logoutFlags);
      write32(plan->state.data() + 192, 0);
      write32(plan->state.data() + 308, disconnectReason);
      irfq_infinite_declarative_action_v2 disconnect{};
      disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
      disconnect.reason_code = disconnectReason;
      plan->actions.push_back(disconnect);
    }
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (inbound.msgType == "2" && inbound.admin && !inbound.application && inbound.sequence == expectedTarget
      && inbound.identityMatches && inbound.timeMatches && inbound.dictionaryValid && !inbound.disconnected
      && inbound.resendRangeValid && read32(session.state.data() + 220) == RECOVERY_NONE
      && read32(session.state.data() + 292) == CONTINUATION_NONE
      && request.next_original_state == IRFQ_INFINITE_SEQUENCE_VALUE_V2
      && request.next_original_value <= read64(session.state.data() + 132)) {
    const auto senderSequence = read64(session.state.data() + 132);
    const auto end = inbound.resendEndInclusive == 0 ? senderSequence : inbound.resendEndInclusive + 1;
    if (inbound.resendBegin > end) {
      throw std::invalid_argument("Direct ResendRequest range");
    }
    irfq_infinite_declarative_action_v2 disposition{};
    disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
    disposition.disposition = IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2;
    disposition.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    disposition.sequence_begin = inbound.sequence;
    disposition.sequence_end_exclusive = inbound.sequence + 1;
    disposition.input_offset = 68;
    disposition.input_length = frameLength;
    std::copy_n(request.payload.data, 32, disposition.binding_sha256);
    plan->actions.push_back(disposition);
    if (inbound.resendBegin != end) {
      write32(plan->state.data() + 220, RECOVERY_RESEND_REQUEST);
      write32(plan->state.data() + 224, RECOVERY_PHASE_STORED_RANGE);
      write64(plan->state.data() + 228, inbound.resendBegin);
      write64(plan->state.data() + 236, end);
      write64(plan->state.data() + 244, inbound.resendBegin);
      std::copy_n(request.payload.data, 32, plan->state.begin() + 252);
      write32(plan->state.data() + 292, CONTINUATION_RESEND);
      write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan->state.data() + 300, inbound.resendBegin);
    }
    plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
    return plan;
  }
  if (inbound.application
      || (inbound.msgType == "4" && inbound.outputs.empty() && !inbound.disconnected
          && inbound.nextTargetSequence > expectedTarget)) {
    if (inbound.bodyLength == 0 || inbound.bodyOffset + inbound.bodyLength > frameLength) {
      throw std::invalid_argument("Inbound application body");
    }
    const auto bodyDigest = [&] {
      Sha256 bodySha;
      bodySha.update(frameBytes + inbound.bodyOffset, static_cast<std::size_t>(inbound.bodyLength));
      return bodySha.finish();
    }();
    std::array<std::uint8_t, 32> eventSubject{};
    std::copy_n(request.payload.data, eventSubject.size(), eventSubject.begin());
    plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2;
    plan->applicationDispatch = inbound.application;
    plan->subjectSequence = inbound.sequence;
    plan->subject = applicationDecisionSubject(
        session,
        request.kind,
        request.stage,
        request.event,
        request.expected_epoch,
        request.expected_revision,
        eventSubject,
        inbound.sequence,
        IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2,
        0,
        68 + inbound.bodyOffset,
        inbound.bodyLength,
        inbound.msgType,
        bodyDigest);
    plan->msgType = inbound.msgType;
    plan->inputSource = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
    plan->inputOffset = 68 + inbound.bodyOffset;
    plan->inputLength = inbound.bodyLength;
    plan->sourceLength = request.payload.length;
    plan->contentDigest = bodyDigest;
    Sha256 reborrowSha;
    reborrowSha.update(reinterpret_cast<const std::uint8_t *>(REBORROW_DOMAIN), sizeof(REBORROW_DOMAIN) - 1);
    const std::uint8_t zero = 0;
    reborrowSha.update(&zero, 1);
    std::array<std::uint8_t, 16> reborrowFields{};
    write32(reborrowFields.data(), plan->inputSource);
    write32(reborrowFields.data() + 4, plan->inputItemIndex);
    write64(reborrowFields.data() + 8, plan->sourceLength);
    reborrowSha.update(reborrowFields.data(), reborrowFields.size());
    reborrowSha.update(request.payload.data, static_cast<std::size_t>(request.payload.length));
    plan->reborrowDigest = reborrowSha.finish();
    return plan;
  }
  irfq_infinite_declarative_action_v2 disposition{};
  disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
  const auto lastLegal = static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 1;
  const bool ordinarySuccessor
      = (expectedTarget < lastLegal && inbound.nextTargetSequence == expectedTarget + 1)
        || (expectedTarget == lastLegal
            && inbound.nextTargetSequence == static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2));
  if (inbound.nextTargetSequence != expectedTarget && !ordinarySuccessor) {
    throw std::invalid_argument("Inbound target transition");
  }
  disposition.disposition = ordinarySuccessor ? IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2
                                              : IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2;
  disposition.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
  disposition.sequence_begin = inbound.sequence;
  disposition.sequence_end_exclusive = inbound.sequence + 1;
  disposition.input_offset = 68;
  disposition.input_length = frameLength;
  std::copy_n(request.payload.data, 32, disposition.binding_sha256);
  const auto sentLogout
      = std::find(inbound.outputMsgTypes.begin(), inbound.outputMsgTypes.end(), "5") != inbound.outputMsgTypes.end();
  const bool baseSentLogout = (sessionFlags & UINT64_C(16)) != 0;
  const bool orderlyLogout = heldAttached && ordinarySuccessor && inbound.identityMatches && inbound.timeMatches
                             && inbound.dictionaryValid && inbound.msgType == "5" && inbound.disconnected
                             && (sentLogout || baseSentLogout);
  const auto dispositionReason
      = !inbound.identityMatches ? IRFQ_INFINITE_REASON_IDENTITY_MISMATCH_V2
        : !inbound.timeMatches   ? IRFQ_INFINITE_REASON_LATENCY_V2
        : orderlyLogout          ? IRFQ_INFINITE_REASON_NONE_V2
        : inbound.disconnected   ? IRFQ_INFINITE_REASON_PROTOCOL_V2
        : std::find(inbound.outputMsgTypes.begin(), inbound.outputMsgTypes.end(), "3") != inbound.outputMsgTypes.end()
            ? IRFQ_INFINITE_REASON_PROTOCOL_V2
            : IRFQ_INFINITE_REASON_NONE_V2;
  disposition.reason_code = dispositionReason;
  plan->actions.push_back(disposition);
  appendOutputs();
  if (inbound.disconnected || !inbound.identityMatches || !inbound.timeMatches) {
    const auto logoutFlags
        = heldAttached ? (sentLogout ? UINT64_C(16) : UINT64_C(0)) | (orderlyLogout ? UINT64_C(8) : UINT64_C(0))
                       : UINT64_C(0);
    const auto disconnectReason = preserveCompletedLogoutReason(
        session.state,
        !inbound.identityMatches ? IRFQ_INFINITE_REASON_IDENTITY_MISMATCH_V2
        : !inbound.timeMatches   ? IRFQ_INFINITE_REASON_LATENCY_V2
        : orderlyLogout ? (baseSentLogout ? IRFQ_INFINITE_REASON_VENUE_LOGOUT_V2 : IRFQ_INFINITE_REASON_PEER_LOGOUT_V2)
                        : IRFQ_INFINITE_REASON_PROTOCOL_V2);
    write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(256) | logoutFlags);
    write32(plan->state.data() + 192, 0);
    write32(plan->state.data() + 308, disconnectReason);
    irfq_infinite_declarative_action_v2 disconnect{};
    disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
    disconnect.reason_code = disconnectReason;
    plan->actions.push_back(disconnect);
  }
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

const char *reasonText(std::uint32_t reason) {
  static constexpr const char *TEXT[]{
      "",
      "Identity mismatch",
      "Session time",
      "Latency",
      "Sequence",
      "Dictionary",
      "Reset rejected",
      "Heartbeat timeout",
      "Protocol",
      "Integrity"};
  if (reason == IRFQ_INFINITE_REASON_VENUE_LOGOUT_V2) {
    return "Venue logout";
  }
  if (reason == 0 || reason >= std::size(TEXT)) {
    throw std::invalid_argument("Admin reason");
  }
  return TEXT[reason];
}

std::unique_ptr<PendingPlan> adminLogoutPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto reason = read32(request.payload.data + 32);
  if (!attachedForAdmin(session) || request.payload.length != 36) {
    throw std::invalid_argument("Logout event");
  }
  const auto output = FIX::InfiniteSessionPlanner::logout(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      read64(session.state.data() + 132),
      read64(session.state.data() + 144),
      request.now_utc_ns,
      reasonText(reason),
      read64(session.state.data() + 152),
      &session.dictionaries,
      &session.staticProfile);
  return adminOutputPlan(session, request, output, '5', read32(session.state.data() + 192), reason);
}

std::unique_ptr<PendingPlan> adminResendRequestPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto begin = read64(request.payload.data + 32);
  const auto end = read64(request.payload.data + 40);
  if (!attachedForAdmin(session) || request.payload.length != 48 || begin != read64(session.state.data() + 144)
      || end != 0) {
    throw std::invalid_argument("ResendRequest event");
  }
  const auto output = FIX::InfiniteSessionPlanner::resendRequest(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      read64(session.state.data() + 132),
      read64(session.state.data() + 144),
      request.now_utc_ns,
      read64(session.state.data() + 152),
      &session.dictionaries,
      &session.staticProfile);
  return adminOutputPlan(
      session,
      request,
      output,
      '2',
      read32(session.state.data() + 192),
      IRFQ_INFINITE_REASON_NONE_V2);
}

std::unique_ptr<PendingPlan> adminLogonPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  if (request.payload.length != 32 || read64(session.state.data() + 180) != SESSION_FLAG_ENABLED
      || read32(session.state.data() + 128) != IRFQ_INFINITE_SEQUENCE_VALUE_V2
      || read32(session.state.data() + 140) != IRFQ_INFINITE_SEQUENCE_VALUE_V2
      || request.next_original_state != IRFQ_INFINITE_SEQUENCE_VALUE_V2
      || request.next_original_value != read64(session.state.data() + 132)) {
    throw std::invalid_argument("Logon event");
  }
  const auto output = FIX::InfiniteSessionPlanner::logon(
      session.profile.beginString,
      session.profile.venueCompId,
      session.profile.participantCompId,
      read32(session.state.data() + 188),
      read64(session.state.data() + 132),
      read64(session.state.data() + 144),
      request.now_utc_ns,
      read64(session.state.data() + 152),
      &session.dictionaries,
      &session.staticProfile);
  auto plan = adminOutputPlan(session, request, output, 'A', 0, IRFQ_INFINITE_REASON_NONE_V2);
  write64(plan->state.data() + 112, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 120, static_cast<std::uint64_t>(request.now_utc_ns));
  write64(plan->state.data() + 180, UINT64_C(1) | UINT64_C(2) | UINT64_C(4) | UINT64_C(128));
  write32(plan->state.data() + 288, 10);
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::unique_ptr<PendingPlan> timerPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  const auto lastSentTai = readI64(session.state.data() + 96);
  const auto lastReceivedTai = readI64(session.state.data() + 112);
  const auto sessionFlags = read64(session.state.data() + 180);
  const bool attached = (sessionFlags & UINT64_C(135)) == UINT64_C(135);
  if (request.payload.length != 32 || !attached || lastSentTai <= 0 || lastReceivedTai <= 0) {
    throw std::invalid_argument("Timer event");
  }
  const auto senderState = read32(session.state.data() + 128);
  const bool senderExhausted = senderState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2;
  const auto senderSequence
      = nonallocatingRecoveryClassificationScratch(senderState, read64(session.state.data() + 132));
  const auto targetSequence = nonallocatingRecoveryClassificationScratch(
      read32(session.state.data() + 140),
      read64(session.state.data() + 144));
  const auto planTimer = [&](const FIX::TimeRange &sessionTime, const FIX::TimeRange &logonTime, bool nonStop) {
    return FIX::InfiniteSessionPlanner::timer(
        session.profile.beginString,
        session.profile.venueCompId,
        session.profile.participantCompId,
        read32(session.state.data() + 188),
        senderSequence,
        targetSequence,
        readI64(session.state.data() + 72),
        request.now_tai_ns,
        request.now_utc_ns,
        lastSentTai,
        lastReceivedTai,
        sessionFlags,
        read32(session.state.data() + 192),
        session.profile.logonTimeout,
        session.profile.logoutTimeout,
        sessionTime,
        logonTime,
        nonStop,
        read64(session.state.data() + 152),
        &session.dictionaries,
        &session.staticProfile);
  };
  const auto seconds = [](std::uint32_t value) {
    return FIX::UtcTimeOnly(
        static_cast<int>(value / 3600),
        static_cast<int>(value / 60 % 60),
        static_cast<int>(value % 60));
  };
  const auto &schedule = session.profile.schedule;
  const FIX::TimeRange sessionTime(
      seconds(schedule[1]),
      seconds(schedule[3]),
      static_cast<int>(schedule[0] + 1),
      static_cast<int>(schedule[2] + 1));
  const FIX::TimeRange logonTime(
      seconds(schedule[5]),
      seconds(schedule[7]),
      static_cast<int>(schedule[4] + 1),
      static_cast<int>(schedule[6] + 1));
  auto output = planTimer(sessionTime, logonTime, session.profile.scheduleMode == 1);
  if (senderExhausted && !output.output.empty()) {
    if (output.disconnected) {
      output.output.clear();
    } else {
      throw std::invalid_argument("Timer output with exhausted sender");
    }
  }
  const auto disconnectReason = output.disconnected ? output.disconnectReason : IRFQ_INFINITE_REASON_NONE_V2;
  if (!output.output.empty()) {
    const char msgType = output.output.find("\00135=0\001") != std::string::npos   ? '0'
                         : output.output.find("\00135=1\001") != std::string::npos ? '1'
                         : output.output.find("\00135=5\001") != std::string::npos ? '5'
                                                                                   : '\0';
    if (msgType == '\0') {
      throw std::logic_error("Timer output type");
    }
    return adminOutputPlan(session, request, output, msgType, output.testRequestCount, disconnectReason);
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  const bool clearTestRequests = output.disconnected || (sessionFlags & (UINT64_C(16) | UINT64_C(256))) != 0;
  write32(plan->state.data() + 192, clearTestRequests ? 0 : output.testRequestCount);
  if (output.disconnected) {
    write64(plan->state.data() + 180, read64(plan->state.data() + 180) | UINT64_C(256));
    write32(plan->state.data() + 308, disconnectReason);
    irfq_infinite_declarative_action_v2 disconnect{};
    disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
    disconnect.reason_code = disconnectReason;
    plan->actions.push_back(disconnect);
  }
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::unique_ptr<PendingPlan> transportClosedPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  const auto recoveryKind = read32(plan->state.data() + 220);
  if (recoveryKind != RECOVERY_LOGON_789) {
    write32(plan->state.data() + 168, 0);
    write64(plan->state.data() + 172, 0);
  }
  write64(plan->state.data() + 180, SESSION_FLAG_ENABLED);
  write32(plan->state.data() + 188, session.profile.heartbeatMode == 1 ? session.profile.configuredHeartbeat : 0);
  write32(plan->state.data() + 192, 0);
  if (recoveryKind != RECOVERY_NONE && read32(plan->state.data() + 292) == CONTINUATION_RESEND) {
    write32(plan->state.data() + 292, CONTINUATION_NONE);
    write32(plan->state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
    write64(plan->state.data() + 300, 0);
  }
  write32(plan->state.data() + 288, 0);
  write32(plan->state.data() + 308, IRFQ_INFINITE_REASON_NONE_V2);
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::unique_ptr<PendingPlan> scheduledResetDecisionPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  std::int64_t boundary = 0;
  if (request.payload.length != 40 || !scheduledBoundary(session.profile, readI64(session.state.data() + 72), boundary)
      || readI64(request.payload.data + 32) != boundary || request.now_utc_ns < boundary) {
    throw std::invalid_argument("Scheduled reset trigger");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  plan->pendingStatus = IRFQ_INFINITE_STATUS_NEED_EPOCH_RESET_DECISION_V2;
  std::copy_n(request.payload.data, plan->subject.size(), plan->subject.begin());
  return plan;
}

std::unique_ptr<PendingPlan> targetCasPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  if (request.payload.length != 56) {
    throw std::invalid_argument("target CAS payload");
  }
  const auto expectedState = read32(request.payload.data + 32);
  const auto expectedValue = read64(request.payload.data + 36);
  const auto successorState = read32(request.payload.data + 44);
  const auto successorValue = read64(request.payload.data + 48);
  const auto lastLegal = static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2) - 1;
  const bool legalSuccessor = expectedState == IRFQ_INFINITE_SEQUENCE_VALUE_V2
                              && ((expectedValue < lastLegal && successorState == IRFQ_INFINITE_SEQUENCE_VALUE_V2
                                   && successorValue > expectedValue && successorValue <= lastLegal)
                                  || (expectedValue == lastLegal
                                      && successorState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2 && successorValue == 0));
  if (expectedState != read32(session.state.data() + 140) || expectedValue != read64(session.state.data() + 144)
      || !validSequence(successorState, successorValue) || !legalSuccessor) {
    throw std::invalid_argument("target CAS transition");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  write32(plan->state.data() + 140, successorState);
  write64(plan->state.data() + 144, successorValue);
  irfq_infinite_declarative_action_v2 action{};
  action.kind = IRFQ_INFINITE_ACTION_TARGET_ADVANCE_V2;
  action.sequence_begin = expectedValue;
  action.sequence_end_exclusive = successorValue;
  std::copy_n(request.payload.data, 32, action.binding_sha256);
  plan->actions.push_back(action);
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::unique_ptr<PendingPlan> processingFrontierPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  if (request.payload.length != 80 || !nonzero(request.payload.data + 48, 32)) {
    throw std::invalid_argument("processing frontier payload");
  }
  const auto expected = read64(request.payload.data + 32);
  const auto successor = read64(request.payload.data + 40);
  const auto targetState = read32(session.state.data() + 140);
  const auto targetValue = read64(session.state.data() + 144);
  if (expected != read64(session.state.data() + 152) || successor <= expected
      || (targetState == IRFQ_INFINITE_SEQUENCE_VALUE_V2 && successor >= targetValue)
      || (targetState == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2
          && successor >= static_cast<std::uint64_t>(IRFQ_INFINITE_FIX_SEQUENCE_BOUND_V2))) {
    throw std::invalid_argument("processing frontier transition");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = session.epoch;
  plan->resultRevision = session.revision + 1;
  plan->state = session.state;
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  write64(plan->state.data() + 152, successor);
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

std::unique_ptr<PendingPlan> resetFinalPlan(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_prepare_request_v2 &request) {
  constexpr std::uint32_t RESET_LOGON = 1;
  constexpr std::uint32_t SCHEDULED = 2;
  const auto *payload = request.payload.data + 32;
  const auto responseMode = read32(payload + 32);
  const auto newEpoch = read64(payload + 36);
  const auto creationTaiNs = readI64(payload + 44);
  const auto creationUtcNs = readI64(payload + 52);
  const auto heldLogonLength = read32(payload + 60);
  std::int64_t boundary = 0;
  if (!nonzero(payload, 32) || (responseMode != RESET_LOGON && responseMode != SCHEDULED) || session.epoch == UINT64_MAX
      || newEpoch != session.epoch + 1 || creationTaiNs <= 0 || creationUtcNs <= 0 || creationTaiNs > request.now_tai_ns
      || creationUtcNs > request.now_utc_ns || heldLogonLength > IRFQ_INFINITE_MAX_FRAME_BYTES_V2
      || request.payload.length != 128 + heldLogonLength
      || (responseMode == SCHEDULED
          && (session.profile.scheduleMode != 2 || heldLogonLength != 0 || nonzero(payload + 64, 32)))
      || (responseMode == RESET_LOGON && heldLogonLength == 0)
      || (session.profile.scheduleMode == 2 && !scheduledBoundary(session.profile, creationUtcNs, boundary))) {
    throw std::invalid_argument("Reset final");
  }
  auto plan = std::make_unique<PendingPlan>();
  plan->id = {session.identity, session.nextPlan++};
  plan->kind = request.kind;
  plan->stage = request.stage;
  plan->event = request.event;
  std::copy_n(request.event_identity_sha256, plan->eventIdentity.size(), plan->eventIdentity.begin());
  plan->baseEpoch = session.epoch;
  plan->baseRevision = session.revision;
  plan->resultEpoch = newEpoch;
  plan->resultRevision = 1;
  plan->state = freshState(session.profile, newEpoch, creationTaiNs, creationUtcNs);
  write64(plan->state.data() + 56, plan->resultRevision);
  write64(plan->state.data() + 80, static_cast<std::uint64_t>(request.now_tai_ns));
  write64(plan->state.data() + 88, static_cast<std::uint64_t>(request.now_utc_ns));
  if (responseMode == RESET_LOGON) {
    Sha256 heldSha;
    heldSha.update(payload + 96, heldLogonLength);
    const auto heldDigest = heldSha.finish();
    FIX::InfiniteDeclaredFrameCursor cursor{};
    std::size_t complete = 0;
    if (!std::equal(heldDigest.begin(), heldDigest.end(), payload + 64)
        || FIX::scanInfiniteDeclaredFrame(
               reinterpret_cast<const char *>(payload + 96),
               heldLogonLength,
               cursor,
               complete)
               != FIX::InfiniteDeclaredFrameScanResult::Ready
        || complete != heldLogonLength) {
      throw std::invalid_argument("Held reset Logon");
    }
    if (hasProhibitedCredentialOrEncryption(payload + 96, heldLogonLength)) {
      throw std::invalid_argument("Held reset Logon prohibited credential");
    }
    const std::string held(reinterpret_cast<const char *>(payload + 96), heldLogonLength);
    const auto inbound = FIX::InfiniteSessionPlanner::inbound(
        session.profile.beginString,
        session.profile.venueCompId,
        session.profile.participantCompId,
        session.profile.heartbeatMode == 1 ? session.profile.configuredHeartbeat : session.profile.minimumHeartbeat,
        1,
        1,
        creationUtcNs,
        request.now_utc_ns,
        creationUtcNs,
        creationUtcNs,
        SESSION_FLAG_ENABLED,
        0,
        1,
        held,
        session.dictionaries,
        staticProfile(session.profile),
        true);
    if (!inbound.admin || inbound.application || !inbound.resetLogon || inbound.msgType != "A" || inbound.sequence != 1
        || inbound.outputs.size() != 1 || inbound.outputMsgTypes.size() != 1 || inbound.outputMsgTypes[0] != "A"
        || inbound.outputSequences.size() != 1 || inbound.outputSequences[0] != 1 || inbound.nextSenderSequence != 2
        || inbound.nextTargetSequence != 2 || !inbound.sessionTimeMatches || !inbound.logonTimeMatches
        || inbound.disconnected
        || (session.profile.heartbeatMode == 1 && inbound.heartbeatSeconds != session.profile.configuredHeartbeat)
        || (session.profile.heartbeatMode == 2
            && (inbound.heartbeatSeconds < session.profile.minimumHeartbeat
                || inbound.heartbeatSeconds > session.profile.maximumHeartbeat))) {
      throw std::invalid_argument("Reset Logon semantics");
    }
    write64(plan->state.data() + 96, static_cast<std::uint64_t>(request.now_tai_ns));
    write64(plan->state.data() + 104, static_cast<std::uint64_t>(request.now_utc_ns));
    write64(plan->state.data() + 112, static_cast<std::uint64_t>(request.now_tai_ns));
    write64(plan->state.data() + 120, static_cast<std::uint64_t>(request.now_utc_ns));
    write64(plan->state.data() + 132, 2);
    write64(plan->state.data() + 144, 2);
    write64(plan->state.data() + 152, 1);
    write64(plan->state.data() + 180, UINT64_C(231));
    write32(plan->state.data() + 188, inbound.heartbeatSeconds);
    write32(plan->state.data() + 288, 10);
    plan->output.assign(inbound.outputs[0].begin(), inbound.outputs[0].end());
    irfq_infinite_declarative_action_v2 action{};
    action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
    action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
    action.msg_type_length = 1;
    action.msg_type[0] = 'A';
    action.sequence_begin = 1;
    action.sequence_end_exclusive = 2;
    action.output_length = plan->output.size();
    Sha256 outputSha;
    outputSha.update(plan->output.data(), plan->output.size());
    const auto outputDigest = outputSha.finish();
    std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
    plan->actions.push_back(action);
  }
  plan->stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan->state.data(), plan->state.size());
  return plan;
}

irfq_infinite_status_v2 resumeResendStore(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_resume_request_v2 &request,
    const irfq_infinite_prepare_response_v2 &response,
    const PrepareOutputView &view) {
  auto &plan = *session.pending;
  const auto count = plan.storeEnd - plan.storeBegin;
  if (request.kind != IRFQ_INFINITE_RESUME_STORE_RANGE_V2 || request.subject_sequence != 0
      || nonzero(request.subject_sha256, 32) || request.decision != 0
      || request.input_source != IRFQ_INFINITE_INPUT_NONE_V2 || request.input_item_index != 0
      || request.input_source_bytes.length != 0 || request.store_range_begin != plan.storeBegin
      || request.store_range_end_exclusive != plan.storeEnd || request.store_row_count != count
      || request.store_rows == nullptr || count == 0 || count > IRFQ_INFINITE_MAX_STORE_ITEMS_V2) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  Range requestRange;
  Range responseRange;
  Range rowRange;
  Range stateRange;
  Range outputRange;
  Range actionRange;
  if (!range(&request, sizeof(request), requestRange) || !range(&response, sizeof(response), responseRange)
      || !range(request.store_rows, count * sizeof(*request.store_rows), rowRange)
      || !range(view.state.data, view.state.capacity, stateRange)
      || !range(view.output.data, view.output.capacity, outputRange)
      || !range(view.actions, static_cast<std::uint64_t>(view.actionCapacity) * sizeof(*view.actions), actionRange)) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  const std::vector<Range> fixed{requestRange, responseRange, rowRange, stateRange, outputRange, actionRange};
  std::vector<Range> frames;
  frames.reserve(count);
  std::vector<FIX::InfiniteStoredFramePlan> retained(count);
  std::uint64_t storeBytes = 0;
  for (std::size_t index = 0; index < count; ++index) {
    const auto &row = request.store_rows[index];
    if (row.sequence != plan.storeBegin + index || row.reserved != 0
        || row.store_class < IRFQ_INFINITE_STORE_CLASS_MANDATORY_APPLICATION_V2
        || row.store_class > IRFQ_INFINITE_STORE_CLASS_PROVEN_GAP_V2
        || row.msg_type_length > IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2
        || row.frame_length > IRFQ_INFINITE_MAX_FRAME_BYTES_V2 || row.frame.length != row.frame_length
        || std::any_of(
            row.msg_type + row.msg_type_length,
            row.msg_type + IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2,
            [](std::uint8_t byte) { return byte != 0; })) {
      return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
    }
    if (storeBytes > IRFQ_INFINITE_MAX_STORE_RANGE_BYTES_V2 - row.frame_length) {
      return IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2;
    }
    storeBytes += row.frame_length;
    const bool provenGap = row.store_class == IRFQ_INFINITE_STORE_CLASS_PROVEN_GAP_V2;
    if (provenGap) {
      if (row.msg_type_length != 0 || row.frame_length != 0 || nonzero(row.frame_sha256, 32)
          || nonzero(row.body_sha256, 32)) {
        return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
      }
      frames.push_back({});
      continue;
    }
    if (row.msg_type_length == 0 || row.frame_length == 0 || row.frame.data == nullptr) {
      return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
    }
    Range frameRange;
    if (!sliceRange(row.frame, IRFQ_INFINITE_MAX_FRAME_BYTES_V2, frameRange) || !disjoint(frameRange, fixed)) {
      return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
    }
    if (std::any_of(frames.begin(), frames.end(), [&](const Range &prior) { return overlaps(prior, frameRange); })) {
      return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
    }
    frames.push_back(frameRange);
    Sha256 frameSha;
    frameSha.update(row.frame.data, row.frame_length);
    const auto digest = frameSha.finish();
    if (!std::equal(digest.begin(), digest.end(), row.frame_sha256)) {
      return IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2;
    }
    try {
      retained[index] = FIX::InfiniteSessionPlanner::storedFrame(
          session.profile.beginString,
          session.profile.venueCompId,
          session.profile.participantCompId,
          read32(session.state.data() + 188),
          nonallocatingRecoveryClassificationScratch(
              read32(session.state.data() + 128),
              read64(session.state.data() + 132)),
          nonallocatingRecoveryClassificationScratch(
              read32(session.state.data() + 140),
              read64(session.state.data() + 144)),
          readI64(plan.state.data() + 88),
          read64(session.state.data() + 152),
          std::string(reinterpret_cast<const char *>(row.frame.data), row.frame_length),
          session.dictionaries,
          session.staticProfile);
    } catch (const std::invalid_argument &) {
      return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
    }
    const std::string declaredType(reinterpret_cast<const char *>(row.msg_type), row.msg_type_length);
    const bool classCompatible
        = (row.store_class == IRFQ_INFINITE_STORE_CLASS_MANDATORY_APPLICATION_V2 && retained[index].application)
          || (row.store_class == IRFQ_INFINITE_STORE_CLASS_REVOCABLE_SUPPRESSED_V2 && retained[index].application)
          || (row.store_class == IRFQ_INFINITE_STORE_CLASS_AH0_RESULT_BLOCK_V2 && retained[index].application
              && (retained[index].msgType == "R" || retained[index].msgType == "UAH0"))
          || (row.store_class == IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2 && retained[index].admin);
    if (!classCompatible || retained[index].sequence != row.sequence || retained[index].msgType != declaredType) {
      return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
    }
    Sha256 bodySha;
    bodySha.update(reinterpret_cast<const std::uint8_t *>(retained[index].body.data()), retained[index].body.size());
    const auto bodyDigest = bodySha.finish();
    if (!std::equal(bodyDigest.begin(), bodyDigest.end(), row.body_sha256)) {
      return IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2;
    }
  }

  const auto appendOutput = [&](const std::string &wire,
                                std::uint32_t outputClass,
                                const std::string &msgType,
                                std::uint64_t begin,
                                std::uint64_t end) {
    const auto offset = plan.output.size();
    plan.output.insert(plan.output.end(), wire.begin(), wire.end());
    irfq_infinite_declarative_action_v2 action{};
    action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
    action.output_class = outputClass;
    if (!copyMessageType(msgType, action.msg_type_length, action.msg_type)) {
      throw std::logic_error("Resend output MsgType");
    }
    action.sequence_begin = begin;
    action.sequence_end_exclusive = end;
    action.output_offset = offset;
    action.output_length = wire.size();
    Sha256 outputSha;
    outputSha.update(reinterpret_cast<const std::uint8_t *>(wire.data()), wire.size());
    const auto outputDigest = outputSha.finish();
    std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
    plan.actions.push_back(action);
  };
  std::size_t index = 0;
  while (index < count) {
    const auto &row = request.store_rows[index];
    if (row.store_class == IRFQ_INFINITE_STORE_CLASS_MANDATORY_APPLICATION_V2
        || row.store_class == IRFQ_INFINITE_STORE_CLASS_AH0_RESULT_BLOCK_V2) {
      const auto &wire = retained[index].output;
      if (wire.empty() || wire.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2) {
        return IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2;
      }
      if (plan.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 - wire.size()) {
        break;
      }
      appendOutput(
          wire,
          IRFQ_INFINITE_OUTPUT_SESSION_RETRANSMIT_V2,
          retained[index].msgType,
          row.sequence,
          row.sequence + 1);
      ++index;
      continue;
    }
    const auto runBegin = index;
    do {
      ++index;
    } while (index < count
             && (request.store_rows[index].store_class == IRFQ_INFINITE_STORE_CLASS_REVOCABLE_SUPPRESSED_V2
                 || request.store_rows[index].store_class == IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2
                 || request.store_rows[index].store_class == IRFQ_INFINITE_STORE_CLASS_PROVEN_GAP_V2));
    auto originalSendingTimeIndex = runBegin;
    while (originalSendingTimeIndex < index
           && request.store_rows[originalSendingTimeIndex].store_class == IRFQ_INFINITE_STORE_CLASS_PROVEN_GAP_V2) {
      ++originalSendingTimeIndex;
    }
    const std::string emptyOriginalSendingTime;
    const auto beginSequence = request.store_rows[runBegin].sequence;
    const auto endSequence = request.store_rows[index - 1].sequence + 1;
    const auto gap = FIX::InfiniteSessionPlanner::gapFill(
        session.profile.beginString,
        session.profile.venueCompId,
        session.profile.participantCompId,
        read32(session.state.data() + 188),
        nonallocatingRecoveryClassificationScratch(
            read32(session.state.data() + 128),
            read64(session.state.data() + 132)),
        nonallocatingRecoveryClassificationScratch(
            read32(session.state.data() + 140),
            read64(session.state.data() + 144)),
        readI64(plan.state.data() + 88),
        beginSequence,
        endSequence - 1,
        read64(session.state.data() + 152),
        &session.dictionaries,
        &session.staticProfile,
        originalSendingTimeIndex == index ? emptyOriginalSendingTime
                                          : retained[originalSendingTimeIndex].originalSendingTime);
    if (gap.output.empty() || gap.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2) {
      return IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2;
    }
    if (plan.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 - gap.output.size()) {
      index = runBegin;
      break;
    }
    appendOutput(gap.output, IRFQ_INFINITE_OUTPUT_GAP_FILL_V2, "4", beginSequence, endSequence);
  }
  const auto nextCursor = plan.storeBegin + index;
  if (nextCursor == read64(plan.state.data() + 236)) {
    if (read32(plan.state.data() + 220) == RECOVERY_LOGON_789
        && read32(plan.state.data() + 224) == RECOVERY_PHASE_STORED_RANGE) {
      const auto finalSequence = read64(session.state.data() + 132) - 1;
      write32(plan.state.data() + 224, RECOVERY_PHASE_FINAL_GAP_FILL);
      write64(plan.state.data() + 228, finalSequence);
      write64(plan.state.data() + 236, finalSequence + 1);
      write64(plan.state.data() + 244, finalSequence);
      write32(plan.state.data() + 292, CONTINUATION_RESEND);
      write64(plan.state.data() + 300, finalSequence);
    } else {
      write32(plan.state.data() + 168, 0);
      write64(plan.state.data() + 172, 0);
      std::fill(plan.state.begin() + 220, plan.state.begin() + 284, std::uint8_t{0});
      write32(plan.state.data() + 292, CONTINUATION_NONE);
      write32(plan.state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
      write64(plan.state.data() + 300, 0);
    }
  } else {
    write64(plan.state.data() + 244, nextCursor);
    write64(plan.state.data() + 300, nextCursor);
  }
  if (!plan.output.empty()) {
    write64(plan.state.data() + 96, read64(plan.state.data() + 80));
    write64(plan.state.data() + 104, read64(plan.state.data() + 88));
  }
  plan.pendingStatus = IRFQ_INFINITE_STATUS_READY_V2;
  plan.stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan.state.data(), plan.state.size());
  return IRFQ_INFINITE_STATUS_READY_V2;
}

irfq_infinite_status_v2 resumeDirectLogonResponse(
    irfq_infinite_session_v2 &session,
    const irfq_infinite_resume_request_v2 &request,
    const irfq_infinite_prepare_response_v2 &response,
    const PrepareOutputView &view) {
  auto &plan = *session.pending;
  if (request.kind != IRFQ_INFINITE_RESUME_STORE_RANGE_V2 || request.subject_sequence != 0
      || nonzero(request.subject_sha256, 32) || request.decision != 0
      || request.input_source != IRFQ_INFINITE_INPUT_NONE_V2 || request.input_item_index != 0
      || request.input_source_bytes.length != 0 || request.store_range_begin != plan.storeBegin
      || request.store_range_end_exclusive != plan.storeEnd || request.store_row_count != 1
      || request.store_rows == nullptr || plan.storeEnd != plan.storeBegin + 1) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  const auto &row = request.store_rows[0];
  if (row.sequence != plan.storeBegin || row.store_class != IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2
      || row.msg_type_length != 1 || row.msg_type[0] != 'A' || row.frame_length == 0
      || row.frame_length > IRFQ_INFINITE_MAX_FRAME_BYTES_V2 || row.reserved != 0
      || row.frame.length != row.frame_length || row.frame.data == nullptr
      || std::any_of(row.msg_type + 1, row.msg_type + IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2, [](std::uint8_t byte) {
           return byte != 0;
         })) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  Range frameRange;
  Range requestRange;
  Range responseRange;
  Range rowRange;
  Range stateRange;
  Range outputRange;
  Range actionRange;
  if (!sliceRange(row.frame, IRFQ_INFINITE_MAX_FRAME_BYTES_V2, frameRange)
      || !range(&request, sizeof(request), requestRange) || !range(&response, sizeof(response), responseRange)
      || !range(request.store_rows, sizeof(*request.store_rows), rowRange)
      || !range(view.state.data, view.state.capacity, stateRange)
      || !range(view.output.data, view.output.capacity, outputRange)
      || !range(view.actions, static_cast<std::uint64_t>(view.actionCapacity) * sizeof(*view.actions), actionRange)
      || !disjoint(frameRange, {requestRange, responseRange, rowRange, stateRange, outputRange, actionRange})) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  Sha256 frameSha;
  frameSha.update(row.frame.data, row.frame_length);
  const auto frameDigest = frameSha.finish();
  if (!std::equal(frameDigest.begin(), frameDigest.end(), row.frame_sha256)) {
    return IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2;
  }
  FIX::InfiniteStoredFramePlan retained;
  try {
    retained = FIX::InfiniteSessionPlanner::storedFrame(
        session.profile.beginString,
        session.profile.venueCompId,
        session.profile.participantCompId,
        read32(plan.state.data() + 188),
        nonallocatingRecoveryClassificationScratch(
            read32(session.state.data() + 128),
            read64(session.state.data() + 132)),
        nonallocatingRecoveryClassificationScratch(
            read32(session.state.data() + 140),
            read64(session.state.data() + 144)),
        readI64(plan.state.data() + 88),
        read64(session.state.data() + 152),
        std::string(reinterpret_cast<const char *>(row.frame.data), row.frame_length),
        session.dictionaries,
        session.staticProfile);
  } catch (const std::invalid_argument &) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  Sha256 bodySha;
  bodySha.update(reinterpret_cast<const std::uint8_t *>(retained.body.data()), retained.body.size());
  const auto bodyDigest = bodySha.finish();
  if (retained.output.empty() || retained.output.size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 || !retained.admin
      || retained.application || retained.msgType != "A" || retained.sequence != plan.storeBegin) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  if (!std::equal(bodyDigest.begin(), bodyDigest.end(), row.body_sha256)) {
    return IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2;
  }
  plan.output.assign(retained.output.begin(), retained.output.end());
  irfq_infinite_declarative_action_v2 action{};
  action.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
  action.output_class = IRFQ_INFINITE_OUTPUT_SESSION_RETRANSMIT_V2;
  action.msg_type_length = 1;
  action.msg_type[0] = 'A';
  action.sequence_begin = retained.sequence;
  action.sequence_end_exclusive = retained.sequence + 1;
  action.output_length = plan.output.size();
  Sha256 outputSha;
  outputSha.update(plan.output.data(), plan.output.size());
  const auto outputDigest = outputSha.finish();
  std::copy(outputDigest.begin(), outputDigest.end(), action.binding_sha256);
  plan.actions.push_back(action);
  write64(plan.state.data() + 96, read64(plan.state.data() + 80));
  write64(plan.state.data() + 104, read64(plan.state.data() + 88));
  plan.pendingStatus = IRFQ_INFINITE_STATUS_READY_V2;
  plan.stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan.state.data(), plan.state.size());
  return IRFQ_INFINITE_STATUS_READY_V2;
}
} // namespace

#ifdef IRFQ_INFINITE_TEST_SUPPORT
namespace FIX {
irfq_infinite_session_v2 *createInfiniteFrameAdapterStockNonconformanceSmokeSessionWithDataDictionaries(
    const std::uint8_t *config,
    std::size_t configLength,
    const std::uint8_t *nativeState,
    std::size_t nativeStateLength,
    std::uint64_t epoch,
    std::uint64_t revision,
    std::int64_t creationTaiNs,
    std::int64_t creationUtcNs,
    const DataDictionaryProvider &dictionaries) noexcept {
  try {
    Profile profile;
    const irfq_infinite_slice_v2 configSlice{config, configLength};
    if (!parseProfile(configSlice, profile) || epoch == 0 || revision == UINT64_MAX) {
      return nullptr;
    }
    const irfq_infinite_slice_v2 stateSlice{nativeState, nativeStateLength};
    if (nativeStateLength == 0) {
      if (revision != 0 || creationTaiNs <= 0 || creationUtcNs <= 0) {
        return nullptr;
      }
      std::int64_t boundary = 0;
      if (profile.scheduleMode == 2 && !scheduledBoundary(profile, creationUtcNs, boundary)) {
        return nullptr;
      }
    } else {
      if (creationTaiNs != 0 || creationUtcNs != 0 || !validNativeState(stateSlice, profile, epoch, revision)) {
        return nullptr;
      }
    }
    auto session = makeInfiniteSession(
        std::move(profile),
        stateSlice,
        epoch,
        revision,
        creationTaiNs,
        creationUtcNs,
        dictionaries);
    return session.release();
  } catch (...) {
    return nullptr;
  }
}

bool computeInfiniteFrameAdapterStockNonconformanceSmokeIdentity(
    const irfq_infinite_session_v2 *session,
    const irfq_infinite_prepare_request_v2 &request,
    std::uint8_t *identity) noexcept {
  if (session == nullptr || identity == nullptr) {
    return false;
  }
  const auto value = eventIdentity(session->profile, request);
  std::copy(value.begin(), value.end(), identity);
  return true;
}

std::array<std::uint8_t, 32> computeInfiniteFrameAdapterStockNonconformanceSmokeSha256(
    const std::uint8_t *bytes,
    std::size_t length) noexcept {
  Sha256 sha;
  sha.update(bytes, length);
  return sha.finish();
}

void forceInfiniteFrameAdapterStockNonconformanceSmokeNextPlanOverflow(irfq_infinite_session_v2 *session) noexcept {
  if (session != nullptr) {
    session->nextPlan = UINT64_MAX;
  }
}

void resetInfiniteFrameAdapterStockNonconformanceSmokeScrubObservations() noexcept { scrubObservation = {true, {}}; }

void stopInfiniteFrameAdapterStockNonconformanceSmokeScrubObservations() noexcept { scrubObservation.enabled = false; }

std::array<std::uint32_t, 4> infiniteFrameAdapterStockNonconformanceSmokeScrubObservations() noexcept {
  return scrubObservation.counts;
}

void resetInfiniteFrameAdapterStockNonconformanceSmokeSha256ScrubObservations() noexcept {
  sha256ScrubObservation = {true, {}};
}

void stopInfiniteFrameAdapterStockNonconformanceSmokeSha256ScrubObservations() noexcept {
  sha256ScrubObservation.enabled = false;
}

std::array<std::uint32_t, 4> infiniteFrameAdapterStockNonconformanceSmokeSha256ScrubObservations() noexcept {
  return sha256ScrubObservation.counts;
}

bool verifyInfiniteFrameAdapterStockNonconformanceSmokeSha256ZeroizesStorage() noexcept {
  static constexpr const char *MULTI_BLOCK_SECRET
      = "553=alice\001554=super-secret-credential-payload-0123456789abcdefghijklmnopqrstuvwxyz\001";
  static constexpr const char *PARTIAL_BLOCK_SECRET = "553=bob\001554=short-secret\001";
  const auto checkStorage = [](const char *input, bool callFinish) noexcept {
    alignas(Sha256) std::array<std::uint8_t, sizeof(Sha256)> storage{};
    auto *sha = ::new (storage.data()) Sha256();
    sha->update(reinterpret_cast<const std::uint8_t *>(input), std::strlen(input));
    const bool liveNonZero = !allZeroBytes(storage.data(), storage.size());
    if (callFinish) {
      const auto digest = sha->finish();
      (void)digest;
    }
    sha->~Sha256();
    return liveNonZero && allZeroBytes(storage.data(), storage.size());
  };
  return checkStorage(MULTI_BLOCK_SECRET, true) && checkStorage(PARTIAL_BLOCK_SECRET, false);
}

#ifdef IRFQ_INFINITE_EMBED_DICTIONARIES
bool verifyInfiniteFrameAdapterStockNonconformanceSmokeEmbeddedDigestCheck(
    const std::uint8_t *config,
    std::size_t configLength,
    std::size_t tamperIndex,
    std::size_t tamperOffset) noexcept {
  try {
    Profile profile;
    const irfq_infinite_slice_v2 configSlice{config, configLength};
    if (!parseProfile(configSlice, profile) || tamperIndex >= INFINITE_EMBEDDED_DICTIONARY_COUNT) {
      return false;
    }
    std::array<InfiniteEmbeddedDictionary, INFINITE_EMBEDDED_DICTIONARY_COUNT> table{};
    for (std::size_t index = 0; index < INFINITE_EMBEDDED_DICTIONARY_COUNT; ++index) {
      table[index] = irfq_infinite_embedded_dictionaries_v1[index];
    }
    const auto &original = table[tamperIndex];
    if (original.data == nullptr || tamperOffset >= original.size) {
      return false;
    }
    std::vector<unsigned char> tampered(original.data, original.data + original.size);
    tampered[tamperOffset] ^= 0x01;
    table[tamperIndex] = {tampered.data(), tampered.size()};
    FIX::DataDictionaryProvider dictionaries;
    return !loadVerifiedEmbeddedDictionaries(profile, table.data(), table.size(), dictionaries);
  } catch (...) {
    return false;
  }
}
#endif

bool infiniteFrameAdapterStockNonconformanceSmokePendingPlanRetainsBusinessRejectRefId() noexcept {
  return retainsBusinessRejectRefId<PendingPlan>(0);
}

void scrubInfiniteFrameAdapterStockNonconformanceSmokePendingBusinessRejectRefId(
    irfq_infinite_session_v2 *session) noexcept {
  if (session != nullptr && session->pending) {
    scrubRetainedBusinessRejectRefId(*session->pending, 0);
  }
}
} // namespace FIX
#endif

extern "C" irfq_infinite_status_v2 irfq_infinite_scan_v2(
    const irfq_infinite_scan_request_v2 *request,
    irfq_infinite_scan_response_v2 *response) noexcept {
  try {
    const auto envelope = validateEnvelope(request, response);
    if (envelope != IRFQ_INFINITE_STATUS_OK_V2) {
      return envelope;
    }
    Range requestRange;
    Range responseRange;
    Range inputRange;
    range(request, sizeof(*request), requestRange);
    range(response, sizeof(*response), responseRange);
    if (request->input.length > IRFQ_INFINITE_MAX_SCAN_BYTES_V2) {
      return publish(response, IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2);
    }
    if (!sliceRange(request->input, IRFQ_INFINITE_MAX_SCAN_BYTES_V2, inputRange)
        || !disjoint(inputRange, {requestRange, responseRange}) || !validScanCursor(request->input, request->cursor)) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    FIX::InfiniteDeclaredFrameCursor cursor{
        0,
        static_cast<std::size_t>(request->cursor.scan_offset),
        static_cast<std::size_t>(request->cursor.body_length),
        static_cast<std::size_t>(request->cursor.checksum_begin),
        request->cursor.stage,
        request->cursor.body_length_has_digit != 0};
    std::size_t complete = 0;
    const auto result = FIX::scanInfiniteDeclaredFrame(
        reinterpret_cast<const char *>(request->input.data),
        static_cast<std::size_t>(request->input.length),
        cursor,
        complete);
    if (result == FIX::InfiniteDeclaredFrameScanResult::Malformed) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (result == FIX::InfiniteDeclaredFrameScanResult::TooLarge) {
      return publish(response, IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2);
    }
    if (result == FIX::InfiniteDeclaredFrameScanResult::Ready) {
      response->complete_prefix_length = complete;
      return publish(response, IRFQ_INFINITE_STATUS_FRAME_READY_V2);
    }
    if (cursor.stage == IRFQ_INFINITE_SCAN_BODY_V2 && cursor.checksumBegin > request->input.length) {
      cursor.stage = IRFQ_INFINITE_SCAN_BODY_LENGTH_V2;
      cursor.checksumBegin = 0;
    }
    response->cursor
        = {cursor.scanOffset,
           cursor.bodyLength,
           cursor.checksumBegin,
           cursor.stage,
           cursor.bodyLengthHasDigit ? IRFQ_INFINITE_YES_V2 : IRFQ_INFINITE_NO_V2};
    return publish(response, IRFQ_INFINITE_STATUS_NEED_MORE_V2);
  } catch (...) {
    return publish(response, IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
}

extern "C" irfq_infinite_status_v2 irfq_infinite_session_create_v2(
    const irfq_infinite_session_create_request_v2 *request,
    irfq_infinite_session_create_response_v2 *response) noexcept {
  try {
    const auto envelope = validateEnvelope(request, response);
    if (envelope != IRFQ_INFINITE_STATUS_OK_V2) {
      return envelope;
    }
    Range requestRange;
    Range responseRange;
    Range configRange;
    Range stateRange;
    range(request, sizeof(*request), requestRange);
    range(response, sizeof(*response), responseRange);
    if (request->canonical_session_create_config.length > IRFQ_INFINITE_MAX_PREPARE_PAYLOAD_BYTES_V2
        || request->native_state.length > IRFQ_INFINITE_NATIVE_STATE_BYTES_V2) {
      return publish(response, IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2);
    }
    if (request->reserved != 0 || request->snapshot_codec_version != IRFQ_INFINITE_SNAPSHOT_CODEC_VERSION_V2
        || request->session_epoch == 0 || request->cache_revision == UINT64_MAX
        || !sliceRange(
            request->canonical_session_create_config,
            IRFQ_INFINITE_MAX_PREPARE_PAYLOAD_BYTES_V2,
            configRange)
        || !sliceRange(request->native_state, IRFQ_INFINITE_NATIVE_STATE_BYTES_V2, stateRange)
        || !disjoint(configRange, {requestRange, responseRange, stateRange})
        || !disjoint(stateRange, {requestRange, responseRange, configRange})) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    Profile profile;
    if (!parseProfile(request->canonical_session_create_config, profile)) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (request->native_state.length == 0) {
      if (request->cache_revision != 0 || request->creation_tai_ns <= 0 || request->creation_utc_ns <= 0) {
        return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      std::int64_t boundary = 0;
      if (profile.scheduleMode == 2 && !scheduledBoundary(profile, request->creation_utc_ns, boundary)) {
        return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
    } else if (
        request->creation_tai_ns != 0 || request->creation_utc_ns != 0
        || !validNativeState(request->native_state, profile, request->session_epoch, request->cache_revision)) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    FIX::DataDictionaryProvider dictionaries;
    if (!governedDictionaries(profile, dictionaries)) {
      return publish(response, IRFQ_INFINITE_STATUS_PROFILE_UNAVAILABLE_V2);
    }
    auto session = makeInfiniteSession(
        std::move(profile),
        request->native_state,
        request->session_epoch,
        request->cache_revision,
        request->creation_tai_ns,
        request->creation_utc_ns,
        dictionaries);
    if (!session) {
      return publish(response, IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
    }
    response->cache_epoch = request->session_epoch;
    response->cache_revision = request->cache_revision;
    response->session = session.release();
    return publish(response, IRFQ_INFINITE_STATUS_OK_V2);
  } catch (...) {
    return publish(response, IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
}

extern "C" irfq_infinite_status_v2 irfq_infinite_prepare_v2(
    irfq_infinite_session_v2 *session,
    const irfq_infinite_prepare_request_v2 *request,
    irfq_infinite_prepare_response_v2 *response) noexcept {
  try {
    PrepareOutputView outputView;
    const auto envelope = validatePrepareEnvelope(request, response, outputView);
    if (envelope != IRFQ_INFINITE_STATUS_OK_V2) {
      return envelope;
    }
    if (session == nullptr) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->terminal) {
      return publish(response, IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    if (request->payload.length > IRFQ_INFINITE_MAX_PREPARE_PAYLOAD_BYTES_V2) {
      return publish(response, IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2);
    }
    if (!validPrepareOutput(*request, *response, outputView) || !validPrepareKind(request->kind)
        || !validStage(request->stage) || !validEvent(request->event)
        || request->application_block_mode > IRFQ_INFINITE_APPLICATION_BLOCK_SEMANTIC_REPLAY_V2
        || !nonzero(request->event_identity_sha256, 32) || request->expected_epoch == 0
        || request->expected_revision == UINT64_MAX || request->now_tai_ns <= 0 || request->now_utc_ns <= 0
        || request->reserved != 0 || request->next_original_state > IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2
        || (request->next_original_state == IRFQ_INFINITE_SEQUENCE_ABSENT_V2 && request->next_original_value != 0)
        || (request->next_original_state != IRFQ_INFINITE_SEQUENCE_ABSENT_V2
            && !validSequence(request->next_original_state, request->next_original_value))) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->pending) {
      return publish(response, IRFQ_INFINITE_STATUS_PLAN_PENDING_V2);
    }
    if (request->expected_epoch != session->epoch) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (request->expected_revision != session->revision || session->revision == UINT64_MAX) {
      return publish(response, IRFQ_INFINITE_STATUS_REVISION_MISMATCH_V2);
    }
    if (request->now_tai_ns < readI64(session->state.data() + 80)
        || request->now_utc_ns < readI64(session->state.data() + 88)) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    const auto expectedIdentity = eventIdentity(session->profile, *request);
    if (!std::equal(expectedIdentity.begin(), expectedIdentity.end(), request->event_identity_sha256)) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->nextPlan == UINT64_MAX) {
      throw std::overflow_error("Prepare ID exhausted");
    }
    const bool timerEvent
        = request->kind == IRFQ_INFINITE_PREPARE_RUST_TIMER_V2 && request->event == IRFQ_INFINITE_EVENT_TIMER_TICK_V2;
    const bool controlEvent = request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2;
    const bool inboundEvent = request->kind == IRFQ_INFINITE_PREPARE_REGISTERED_INBOUND_V2
                              && request->stage == IRFQ_INFINITE_STAGE_HEAD_V2
                              && request->event == IRFQ_INFINITE_EVENT_INBOUND_FRAME_V2;
    const bool applicationEvent = (request->kind == IRFQ_INFINITE_PREPARE_AUTHORIZED_APPLICATION_V2
                                   && ((request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
                                        && (request->event == IRFQ_INFINITE_EVENT_ORIGINAL_APPLICATION_V2
                                            || request->event == IRFQ_INFINITE_EVENT_APPLICATION_REPLAY_BEGIN_V2))
                                       || (request->stage == IRFQ_INFINITE_STAGE_READ_R2_V2
                                           && request->event == IRFQ_INFINITE_EVENT_READ_RESULT_BEGIN_V2)))
                                  || (request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2
                                      && ((request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
                                           && request->event == IRFQ_INFINITE_EVENT_CONTINUE_APPLICATION_BLOCK_V2)
                                          || (request->stage == IRFQ_INFINITE_STAGE_READ_R2_V2
                                              && request->event == IRFQ_INFINITE_EVENT_CONTINUE_READ_RESULT_V2)));
    const bool logonNeedsOriginal = request->event == IRFQ_INFINITE_EVENT_ADMIN_LOGON_V2;
    const bool inboundNeedsOriginal = inboundEvent;
    const bool resendNeedsOriginal = request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2
                                     && request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
                                     && request->event == IRFQ_INFINITE_EVENT_CONTINUE_RESEND_V2;
    if ((!timerEvent && !controlEvent && !inboundEvent && !applicationEvent)
        || (!applicationEvent && request->application_block_mode != IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2)
        || ((logonNeedsOriginal || inboundNeedsOriginal || resendNeedsOriginal)
            && request->next_original_state == IRFQ_INFINITE_SEQUENCE_ABSENT_V2)
        || (!logonNeedsOriginal && !inboundNeedsOriginal && !resendNeedsOriginal
            && request->next_original_state != IRFQ_INFINITE_SEQUENCE_ABSENT_V2)
        || request->payload.length < 32 || !nonzero(request->payload.data, 32)) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    const bool recoveryActive = read32(session->state.data() + 220) != RECOVERY_NONE;
    const bool detachedRecovery = read64(session->state.data() + 180) == SESSION_FLAG_ENABLED
                                  && read32(session->state.data() + 292) == CONTINUATION_NONE;
    const bool recoveryEvent = (request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
                                && (request->event == IRFQ_INFINITE_EVENT_CONTINUE_RESEND_V2
                                    || request->event == IRFQ_INFINITE_EVENT_STORED_FRAME_RETRANSMIT_V2
                                    || request->event == IRFQ_INFINITE_EVENT_TRANSPORT_CLOSED_V2
                                    || request->event == IRFQ_INFINITE_EVENT_ADVANCE_PROCESSING_FRONTIER_V2))
                               || (request->stage == IRFQ_INFINITE_STAGE_TARGET_CAS_V2
                                   && request->event == IRFQ_INFINITE_EVENT_ADVANCE_TARGET_V2)
                               || (inboundEvent && detachedRecovery);
    if (recoveryActive && !recoveryEvent) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2 && request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
        && request->event == IRFQ_INFINITE_EVENT_CONTINUE_QUEUED_INBOUND_V2) {
      session->pending = queuedInboundPlan(*session, *request);
    } else if (
        request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2 && request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
        && request->event == IRFQ_INFINITE_EVENT_CONTINUE_RESEND_V2) {
      session->pending = continueResendPlan(*session, *request);
    } else if (applicationEvent) {
      session->pending = applicationPlan(*session, *request);
    } else if (inboundEvent && request->payload.length >= 68) {
      session->pending = registeredInboundPlan(*session, *request);
    } else if (
        request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2 && request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
        && request->event == IRFQ_INFINITE_EVENT_STORED_FRAME_RETRANSMIT_V2 && request->payload.length >= 72) {
      session->pending = storedRetransmitPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_TRANSPORT_CLOSED_V2
        && request->payload.length == 32) {
      session->pending = transportClosedPlan(*session, *request);
    } else if (
        request->kind == IRFQ_INFINITE_PREPARE_RUST_TIMER_V2 && request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
        && request->event == IRFQ_INFINITE_EVENT_TIMER_TICK_V2 && request->payload.length == 32) {
      session->pending = timerPlan(*session, *request);
    } else if (
        request->kind == IRFQ_INFINITE_PREPARE_RUST_SESSION_CONTROL_V2 && request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
        && request->event == IRFQ_INFINITE_EVENT_SCHEDULED_RESET_TRIGGER_V2 && request->payload.length == 40) {
      session->pending = scheduledResetDecisionPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_ADMIN_HEARTBEAT_V2
        && request->payload.length >= 36) {
      session->pending = adminHeartbeatPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_ADMIN_TEST_REQUEST_V2
        && request->payload.length == 32) {
      session->pending = adminTestRequestPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_ADMIN_REJECT_V2
        && request->payload.length >= 52) {
      session->pending = adminRejectPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_ADMIN_LOGOUT_V2
        && request->payload.length == 36) {
      session->pending = adminLogoutPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_ADMIN_RESEND_REQUEST_V2
        && request->payload.length == 48) {
      session->pending = adminResendRequestPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2 && request->event == IRFQ_INFINITE_EVENT_ADMIN_LOGON_V2
        && request->payload.length == 32) {
      session->pending = adminLogonPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_TARGET_CAS_V2 && request->event == IRFQ_INFINITE_EVENT_ADVANCE_TARGET_V2
        && request->payload.length == 56) {
      session->pending = targetCasPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_EVENT_V2
        && request->event == IRFQ_INFINITE_EVENT_ADVANCE_PROCESSING_FRONTIER_V2 && request->payload.length == 80) {
      session->pending = processingFrontierPlan(*session, *request);
    } else if (
        request->stage == IRFQ_INFINITE_STAGE_RESET_FINAL_V2 && request->event == IRFQ_INFINITE_EVENT_FINALIZE_RESET_V2
        && request->payload.length >= 128) {
      session->pending = resetFinalPlan(*session, *request);
    } else {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    const auto status = describePlan(*session->pending, session->profile, outputView, response);
    if (status != IRFQ_INFINITE_STATUS_READY_V2 && status != IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2
        && status != IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2
        && status != IRFQ_INFINITE_STATUS_NEED_EPOCH_RESET_DECISION_V2
        && status != IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2) {
      session->pending.reset();
      session->terminal = true;
    }
    return status;
  } catch (const ProhibitedCredentialOrEncryption &) {
    return publish(response, IRFQ_INFINITE_STATUS_PROHIBITED_CREDENTIAL_OR_ENCRYPTION_V2);
  } catch (const DeclaredLimit &) {
    return publish(response, IRFQ_INFINITE_STATUS_LIMIT_EXCEEDED_V2);
  } catch (const std::invalid_argument &) {
    return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
  } catch (...) {
    if (session != nullptr) {
      session->pending.reset();
      session->terminal = true;
    }
    return publish(response, IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
}

extern "C" irfq_infinite_status_v2 irfq_infinite_resume_v2(
    irfq_infinite_session_v2 *session,
    const irfq_infinite_resume_request_v2 *request,
    irfq_infinite_prepare_response_v2 *response) noexcept {
  const auto failPending = [session, response](irfq_infinite_status_v2 status) noexcept {
    if (session != nullptr) {
      session->pending.reset();
      session->terminal = true;
    }
    return publish(response, status);
  };
  try {
    PrepareOutputView outputView;
    const auto envelope = validatePrepareEnvelope(request, response, outputView);
    if (envelope != IRFQ_INFINITE_STATUS_OK_V2) {
      return failPending(envelope);
    }
    if (session == nullptr) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->terminal) {
      return publish(response, IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    if (!validResumeOutput(*request, *response, outputView) || request->reserved != 0 || request->reserved2 != 0
        || request->kind < IRFQ_INFINITE_RESUME_STORE_RANGE_V2 || request->kind > IRFQ_INFINITE_RESUME_OUTPUT_V2) {
      return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (!session->pending) {
      return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    if (request->prepare_id.high != session->pending->id.high || request->prepare_id.low != session->pending->id.low
        || request->step != session->pending->step) {
      return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    const auto &dispositionId = request->gateway_inbound_disposition_id;
    const bool applicationReject = session->pending->pendingStatus == IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2
                                   && session->pending->applicationDispatch
                                   && request->kind == IRFQ_INFINITE_RESUME_APPLICATION_DECISION_V2
                                   && request->decision == IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2;
    const bool validDispositionId
        = dispositionId.data != nullptr && dispositionId.length != 0
          && std::all_of(dispositionId.data, dispositionId.data + dispositionId.length, [](std::uint8_t byte) {
               return byte >= 0x21 && byte <= 0x7e;
             });
    if (applicationReject ? !validDispositionId : dispositionId.data != nullptr || dispositionId.length != 0) {
      return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->pending->pendingStatus == IRFQ_INFINITE_STATUS_NEED_STORE_RANGE_V2) {
      auto &plan = *session->pending;
      const bool directLogonResponse = plan.kind == IRFQ_INFINITE_PREPARE_REGISTERED_INBOUND_V2
                                       && plan.event == IRFQ_INFINITE_EVENT_INBOUND_FRAME_V2
                                       && read32(plan.state.data() + 220) == RECOVERY_RESEND_REQUEST
                                       && read32(plan.state.data() + 224) == RECOVERY_PHASE_STORED_RANGE
                                       && read64(plan.state.data() + 180) == UINT64_C(135)
                                       && read32(plan.state.data() + 292) == CONTINUATION_NONE;
      if (directLogonResponse) {
        const auto resumed = resumeDirectLogonResponse(*session, *request, *response, outputView);
        if (resumed != IRFQ_INFINITE_STATUS_READY_V2) {
          return failPending(resumed);
        }
        if (plan.step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
          return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
        }
        ++plan.step;
        const auto status = describePlan(plan, session->profile, outputView, response);
        return status == IRFQ_INFINITE_STATUS_READY_V2 || status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2
                   ? status
                   : failPending(status);
      }
      if (plan.event == IRFQ_INFINITE_EVENT_CONTINUE_RESEND_V2) {
        const auto resumed = resumeResendStore(*session, *request, *response, outputView);
        if (resumed != IRFQ_INFINITE_STATUS_READY_V2) {
          return failPending(resumed);
        }
        if (plan.step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
          return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
        }
        ++plan.step;
        const auto status = describePlan(plan, session->profile, outputView, response);
        return status == IRFQ_INFINITE_STATUS_READY_V2 || status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2
                   ? status
                   : failPending(status);
      }
      if (request->kind != IRFQ_INFINITE_RESUME_STORE_RANGE_V2 || request->subject_sequence != 0
          || nonzero(request->subject_sha256, 32) || request->decision != 0
          || request->input_source != IRFQ_INFINITE_INPUT_NONE_V2 || request->input_item_index != 0
          || request->input_source_bytes.length != 0 || request->store_range_begin != plan.storeBegin
          || request->store_range_end_exclusive != plan.storeEnd || request->store_row_count != 1
          || request->store_rows == nullptr || plan.storeEnd != plan.storeBegin + 1
          || request->store_row_count > IRFQ_INFINITE_MAX_STORE_ITEMS_V2) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      const auto &row = request->store_rows[0];
      if (row.sequence != plan.storeBegin || row.store_class != IRFQ_INFINITE_STORE_CLASS_SESSION_ADMIN_V2
          || row.msg_type_length == 0 || row.msg_type_length > IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2
          || row.frame_length == 0 || row.frame_length > IRFQ_INFINITE_MAX_FRAME_BYTES_V2 || row.reserved != 0
          || row.frame.length != row.frame_length || row.frame.data == nullptr
          || std::any_of(
              row.msg_type + row.msg_type_length,
              row.msg_type + IRFQ_INFINITE_MAX_MESSAGE_TYPE_BYTES_V2,
              [](std::uint8_t byte) { return byte != 0; })) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      Range frameRange;
      Range requestRange;
      Range responseRange;
      Range rowRange;
      Range stateRange;
      Range outputRange;
      Range actionRange;
      if (!sliceRange(row.frame, IRFQ_INFINITE_MAX_FRAME_BYTES_V2, frameRange)
          || !range(request, sizeof(*request), requestRange) || !range(response, sizeof(*response), responseRange)
          || !range(request->store_rows, sizeof(*request->store_rows), rowRange)
          || !range(outputView.state.data, outputView.state.capacity, stateRange)
          || !range(outputView.output.data, outputView.output.capacity, outputRange)
          || !range(
              outputView.actions,
              static_cast<std::uint64_t>(outputView.actionCapacity) * sizeof(irfq_infinite_declarative_action_v2),
              actionRange)
          || !disjoint(frameRange, {requestRange, responseRange, rowRange, stateRange, outputRange, actionRange})) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      Sha256 frameSha;
      frameSha.update(row.frame.data, row.frame_length);
      const auto frameDigest = frameSha.finish();
      if (!std::equal(frameDigest.begin(), frameDigest.end(), row.frame_sha256)) {
        return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
      }
      FIX::InfiniteDeclaredFrameCursor cursor{};
      std::size_t complete = 0;
      if (FIX::scanInfiniteDeclaredFrame(
              reinterpret_cast<const char *>(row.frame.data),
              row.frame_length,
              cursor,
              complete)
              != FIX::InfiniteDeclaredFrameScanResult::Ready
          || complete != row.frame_length) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      if (hasProhibitedCredentialOrEncryption(row.frame.data, row.frame_length)) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      const std::string wire(reinterpret_cast<const char *>(row.frame.data), row.frame_length);
      const auto inbound = FIX::InfiniteSessionPlanner::inbound(
          session->profile.beginString,
          session->profile.venueCompId,
          session->profile.participantCompId,
          read32(session->state.data() + 188),
          read64(session->state.data() + 132),
          read64(session->state.data() + 144),
          readI64(session->state.data() + 72),
          readI64(plan.state.data() + 88),
          readI64(session->state.data() + 104),
          readI64(session->state.data() + 120),
          read64(session->state.data() + 180),
          read32(session->state.data() + 192),
          read64(session->state.data() + 152),
          wire,
          session->dictionaries,
          session->staticProfile,
          false,
          true);
      const std::string declaredType(reinterpret_cast<const char *>(row.msg_type), row.msg_type_length);
      if (!inbound.identified || !inbound.sequenceValid || !inbound.identityMatches || !inbound.timeMatches
          || !inbound.dictionaryValid || !inbound.admin || inbound.application || inbound.resetLogon
          || inbound.msgType == "A" || inbound.msgType == "4" || inbound.msgType != declaredType
          || inbound.sequence != row.sequence || inbound.bodyOffset > row.frame_length
          || inbound.bodyLength > row.frame_length - inbound.bodyOffset) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      Sha256 bodySha;
      bodySha.update(row.frame.data + inbound.bodyOffset, static_cast<std::size_t>(inbound.bodyLength));
      const auto bodyDigest = bodySha.finish();
      if (!std::equal(bodyDigest.begin(), bodyDigest.end(), row.body_sha256)) {
        return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
      }
      plan.subjectSequence = row.sequence;
      plan.msgType = inbound.msgType;
      plan.inputSource = IRFQ_INFINITE_INPUT_STORE_ROW_V2;
      plan.inputItemIndex = 0;
      plan.inputOffset = inbound.bodyOffset;
      plan.inputLength = inbound.bodyLength;
      plan.sourceLength = row.frame_length;
      plan.contentDigest = bodyDigest;
      plan.frameDigest = frameDigest;
      Sha256 reborrowSha;
      reborrowSha.update(reinterpret_cast<const std::uint8_t *>(REBORROW_DOMAIN), sizeof(REBORROW_DOMAIN) - 1);
      const std::uint8_t zero = 0;
      reborrowSha.update(&zero, 1);
      std::array<std::uint8_t, 16> reborrowFields{};
      write32(reborrowFields.data(), plan.inputSource);
      write32(reborrowFields.data() + 4, plan.inputItemIndex);
      write64(reborrowFields.data() + 8, plan.sourceLength);
      reborrowSha.update(reborrowFields.data(), reborrowFields.size());
      reborrowSha.update(row.frame.data, row.frame_length);
      plan.reborrowDigest = reborrowSha.finish();
      plan.subject = applicationDecisionSubject(
          *session,
          plan.kind,
          plan.stage,
          plan.event,
          plan.baseEpoch,
          plan.baseRevision,
          plan.eventSubject,
          plan.subjectSequence,
          plan.inputSource,
          plan.inputItemIndex,
          plan.inputOffset,
          plan.inputLength,
          plan.msgType,
          plan.contentDigest);
      Sha256 queueRowSha;
      queueRowSha.update(reinterpret_cast<const std::uint8_t *>(QUEUE_ROW_DOMAIN), sizeof(QUEUE_ROW_DOMAIN) - 1);
      queueRowSha.update(&zero, 1);
      queueRowSha.update(session->profile.binding.data(), session->profile.binding.size());
      std::array<std::uint8_t, 84> queueFields{};
      write64(queueFields.data(), plan.baseEpoch);
      write64(queueFields.data() + 8, plan.baseRevision);
      std::copy(plan.eventSubject.begin(), plan.eventSubject.end(), queueFields.data() + 16);
      write64(queueFields.data() + 48, row.sequence);
      write32(queueFields.data() + 56, row.store_class);
      write32(queueFields.data() + 60, row.msg_type_length);
      queueRowSha.update(queueFields.data(), 64);
      queueRowSha.update(row.msg_type, row.msg_type_length);
      write32(queueFields.data(), row.frame_length);
      queueRowSha.update(queueFields.data(), 4);
      queueRowSha.update(frameDigest.data(), frameDigest.size());
      queueRowSha.update(bodyDigest.data(), bodyDigest.size());
      plan.queueRowSubject = queueRowSha.finish();
      plan.pendingStatus = IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2;
      if (plan.step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
        return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
      }
      ++plan.step;
      const auto status = describePlan(plan, session->profile, outputView, response);
      return status == IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2 ? status : failPending(status);
    }
    if (session->pending->pendingStatus == IRFQ_INFINITE_STATUS_NEED_APPLICATION_DECISION_V2) {
      auto &plan = *session->pending;
      const bool headApplicationInput
          = plan.kind == IRFQ_INFINITE_PREPARE_REGISTERED_INBOUND_V2 && plan.stage == IRFQ_INFINITE_STAGE_HEAD_V2
            && plan.event == IRFQ_INFINITE_EVENT_INBOUND_FRAME_V2
            && plan.inputSource == IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2 && plan.applicationDispatch;
      if (plan.event == IRFQ_INFINITE_EVENT_CONTINUE_QUEUED_INBOUND_V2) {
        if (request->kind != IRFQ_INFINITE_RESUME_APPLICATION_DECISION_V2
            || request->subject_sequence != plan.subjectSequence
            || !std::equal(std::begin(request->subject_sha256), std::end(request->subject_sha256), plan.subject.begin())
            || (request->decision != IRFQ_INFINITE_APPLICATION_DECISION_ALLOW_V2
                && request->decision != IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2)
            || request->input_source != IRFQ_INFINITE_INPUT_STORE_ROW_V2
            || request->input_item_index != plan.inputItemIndex
            || request->input_source_bytes.length != plan.sourceLength || request->store_range_begin != 0
            || request->store_range_end_exclusive != 0 || request->store_rows != nullptr
            || request->store_row_count != 0 || plan.inputOffset > plan.sourceLength
            || plan.inputLength > plan.sourceLength - plan.inputOffset) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        Sha256 reborrowSha;
        reborrowSha.update(reinterpret_cast<const std::uint8_t *>(REBORROW_DOMAIN), sizeof(REBORROW_DOMAIN) - 1);
        const std::uint8_t zero = 0;
        reborrowSha.update(&zero, 1);
        std::array<std::uint8_t, 16> reborrowFields{};
        write32(reborrowFields.data(), request->input_source);
        write32(reborrowFields.data() + 4, request->input_item_index);
        write64(reborrowFields.data() + 8, request->input_source_bytes.length);
        reborrowSha.update(reborrowFields.data(), reborrowFields.size());
        reborrowSha.update(request->input_source_bytes.data, request->input_source_bytes.length);
        if (reborrowSha.finish() != plan.reborrowDigest) {
          return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
        }
        Sha256 frameSha;
        frameSha.update(request->input_source_bytes.data, request->input_source_bytes.length);
        Sha256 bodySha;
        bodySha.update(request->input_source_bytes.data + plan.inputOffset, plan.inputLength);
        if (frameSha.finish() != plan.frameDigest || bodySha.finish() != plan.contentDigest) {
          return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
        }
        FIX::InfiniteDeclaredFrameCursor cursor{};
        std::size_t complete = 0;
        if (FIX::scanInfiniteDeclaredFrame(
                reinterpret_cast<const char *>(request->input_source_bytes.data),
                request->input_source_bytes.length,
                cursor,
                complete)
                != FIX::InfiniteDeclaredFrameScanResult::Ready
            || complete != request->input_source_bytes.length) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        if (hasProhibitedCredentialOrEncryption(
                request->input_source_bytes.data,
                static_cast<std::size_t>(request->input_source_bytes.length))) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        const std::string wire(
            reinterpret_cast<const char *>(request->input_source_bytes.data),
            request->input_source_bytes.length);
        const auto inbound = FIX::InfiniteSessionPlanner::inbound(
            session->profile.beginString,
            session->profile.venueCompId,
            session->profile.participantCompId,
            read32(session->state.data() + 188),
            read64(session->state.data() + 132),
            read64(session->state.data() + 144),
            readI64(session->state.data() + 72),
            readI64(plan.state.data() + 88),
            readI64(session->state.data() + 104),
            readI64(session->state.data() + 120),
            read64(session->state.data() + 180),
            read32(session->state.data() + 192),
            read64(session->state.data() + 152),
            wire,
            session->dictionaries,
            session->staticProfile,
            false,
            true);
        if (!inbound.identified || !inbound.sequenceValid || !inbound.identityMatches || !inbound.timeMatches
            || !inbound.dictionaryValid || !inbound.admin || inbound.application || inbound.resetLogon
            || inbound.msgType != plan.msgType || inbound.msgType == "A" || inbound.msgType == "4"
            || inbound.sequence != plan.subjectSequence || inbound.bodyOffset != plan.inputOffset
            || inbound.bodyLength != plan.inputLength) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        irfq_infinite_declarative_action_v2 disposition{};
        disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
        disposition.disposition = IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2;
        disposition.input_source = IRFQ_INFINITE_INPUT_STORE_ROW_V2;
        disposition.input_item_index = plan.inputItemIndex;
        disposition.sequence_begin = plan.subjectSequence;
        disposition.sequence_end_exclusive = plan.subjectSequence + 1;
        disposition.input_length = plan.sourceLength;
        std::copy(plan.subject.begin(), plan.subject.end(), disposition.binding_sha256);
        disposition.reason_code = request->decision == IRFQ_INFINITE_APPLICATION_DECISION_ALLOW_V2
                                      ? IRFQ_INFINITE_REASON_NONE_V2
                                      : IRFQ_INFINITE_REASON_PROTOCOL_V2;
        plan.actions.push_back(disposition);
        irfq_infinite_declarative_action_v2 erase{};
        erase.kind = IRFQ_INFINITE_ACTION_QUEUE_ERASE_RANGE_V2;
        erase.sequence_begin = plan.storeBegin;
        erase.sequence_end_exclusive = plan.storeEnd;
        Sha256 eraseSha;
        eraseSha.update(reinterpret_cast<const std::uint8_t *>(QUEUE_ERASE_DOMAIN), sizeof(QUEUE_ERASE_DOMAIN) - 1);
        eraseSha.update(&zero, 1);
        eraseSha.update(session->profile.binding.data(), session->profile.binding.size());
        std::array<std::uint8_t, 64> eraseFields{};
        write64(eraseFields.data(), plan.baseEpoch);
        write64(eraseFields.data() + 8, plan.baseRevision);
        std::copy(plan.eventSubject.begin(), plan.eventSubject.end(), eraseFields.data() + 16);
        write64(eraseFields.data() + 48, plan.storeBegin);
        write64(eraseFields.data() + 56, plan.storeEnd);
        eraseSha.update(eraseFields.data(), eraseFields.size());
        std::array<std::uint8_t, 4> count{};
        write32(count.data(), 1);
        eraseSha.update(count.data(), count.size());
        eraseSha.update(plan.queueRowSubject.data(), plan.queueRowSubject.size());
        write32(count.data(), request->decision);
        eraseSha.update(count.data(), count.size());
        const auto eraseDigest = eraseSha.finish();
        std::copy(eraseDigest.begin(), eraseDigest.end(), erase.binding_sha256);
        plan.actions.push_back(erase);
        std::vector<std::string> outputs;
        std::vector<std::string> outputTypes;
        std::vector<std::uint64_t> outputSequences;
        std::uint64_t nextSender = read64(session->state.data() + 132);
        std::uint32_t nextTestRequestCount = read32(session->state.data() + 192);
        if (request->decision == IRFQ_INFINITE_APPLICATION_DECISION_ALLOW_V2) {
          outputs = inbound.outputs;
          outputTypes = inbound.outputMsgTypes;
          outputSequences = inbound.outputSequences;
          nextSender = inbound.nextSenderSequence;
          nextTestRequestCount = inbound.testRequestCount;
        } else {
          const auto reject = FIX::InfiniteSessionPlanner::reject(
              session->profile.beginString,
              session->profile.venueCompId,
              session->profile.participantCompId,
              read32(session->state.data() + 188),
              read64(session->state.data() + 132),
              read64(session->state.data() + 144),
              readI64(plan.state.data() + 88),
              plan.subjectSequence,
              0,
              99,
              plan.msgType,
              read64(session->state.data() + 152),
              &session->dictionaries,
              &session->staticProfile);
          outputs.push_back(reject.output);
          outputTypes.push_back("3");
          outputSequences.push_back(read64(session->state.data() + 132));
          nextSender = reject.nextSenderSequence;
        }
        std::uint64_t outputOffset = 0;
        for (std::size_t index = 0; index < outputs.size(); ++index) {
          if (outputs[index].empty() || outputs[index].size() > IRFQ_INFINITE_MAX_OUTPUT_BYTES_V2 - outputOffset
              || index >= outputTypes.size() || index >= outputSequences.size()) {
            return failPending(IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
          }
          plan.output.insert(plan.output.end(), outputs[index].begin(), outputs[index].end());
          irfq_infinite_declarative_action_v2 output{};
          output.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
          output.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
          if (!copyMessageType(outputTypes[index], output.msg_type_length, output.msg_type)) {
            return failPending(IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
          }
          output.sequence_begin = outputSequences[index];
          output.sequence_end_exclusive = output.sequence_begin + 1;
          output.output_offset = outputOffset;
          output.output_length = outputs[index].size();
          Sha256 outputSha;
          outputSha.update(reinterpret_cast<const std::uint8_t *>(outputs[index].data()), outputs[index].size());
          const auto outputDigest = outputSha.finish();
          std::copy(outputDigest.begin(), outputDigest.end(), output.binding_sha256);
          plan.actions.push_back(output);
          outputOffset += outputs[index].size();
        }
        write64(plan.state.data() + 112, read64(plan.state.data() + 80));
        write64(plan.state.data() + 120, read64(plan.state.data() + 88));
        write32(plan.state.data() + 192, nextTestRequestCount);
        if (!outputs.empty()) {
          write64(plan.state.data() + 96, read64(plan.state.data() + 80));
          write64(plan.state.data() + 104, read64(plan.state.data() + 88));
          writeSenderSuccessor(plan.state, nextSender);
        }
        const auto sentLogout = std::find(outputTypes.begin(), outputTypes.end(), "5") != outputTypes.end();
        if (sentLogout) {
          write64(plan.state.data() + 180, read64(plan.state.data() + 180) | UINT64_C(16));
        }
        if (request->decision == IRFQ_INFINITE_APPLICATION_DECISION_ALLOW_V2 && inbound.disconnected) {
          const bool baseSentLogout = (read64(session->state.data() + 180) & UINT64_C(16)) != 0;
          const bool orderlyLogout = inbound.msgType == "5" && (sentLogout || baseSentLogout);
          const auto logoutFlags
              = (sentLogout ? UINT64_C(16) : UINT64_C(0)) | (orderlyLogout ? UINT64_C(8) : UINT64_C(0));
          const auto disconnectReason = preserveCompletedLogoutReason(
              session->state,
              orderlyLogout
                  ? (baseSentLogout ? IRFQ_INFINITE_REASON_VENUE_LOGOUT_V2 : IRFQ_INFINITE_REASON_PEER_LOGOUT_V2)
                  : IRFQ_INFINITE_REASON_PROTOCOL_V2);
          write64(plan.state.data() + 180, read64(plan.state.data() + 180) | UINT64_C(256) | logoutFlags);
          write32(plan.state.data() + 192, 0);
          write32(plan.state.data() + 308, disconnectReason);
          irfq_infinite_declarative_action_v2 disconnect{};
          disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
          disconnect.reason_code = disconnectReason;
          plan.actions.push_back(disconnect);
        }
        const auto nextCursor = plan.storeEnd;
        if (nextCursor < read64(session->state.data() + 204)) {
          write64(plan.state.data() + 212, nextCursor);
          write32(plan.state.data() + 292, CONTINUATION_QUEUED_INBOUND);
          write32(plan.state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
          write64(plan.state.data() + 300, nextCursor);
        } else {
          write64(plan.state.data() + 196, 0);
          write64(plan.state.data() + 204, 0);
          write64(plan.state.data() + 212, 0);
          write32(plan.state.data() + 292, CONTINUATION_NONE);
          write32(plan.state.data() + 296, IRFQ_INFINITE_APPLICATION_BLOCK_NONE_V2);
          write64(plan.state.data() + 300, 0);
        }
        plan.pendingStatus = IRFQ_INFINITE_STATUS_READY_V2;
        plan.stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan.state.data(), plan.state.size());
        if (plan.step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
          return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
        }
        ++plan.step;
        const auto status = describePlan(plan, session->profile, outputView, response);
        return status == IRFQ_INFINITE_STATUS_READY_V2 || status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2
                   ? status
                   : failPending(status);
      }
      if (request->kind != IRFQ_INFINITE_RESUME_APPLICATION_DECISION_V2
          || request->subject_sequence != plan.subjectSequence
          || !std::equal(std::begin(request->subject_sha256), std::end(request->subject_sha256), plan.subject.begin())
          || (request->decision != IRFQ_INFINITE_APPLICATION_DECISION_ALLOW_V2
              && request->decision != IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2
              && !(
                  request->decision == IRFQ_INFINITE_APPLICATION_DECISION_SAME_OCCURRENCE_REDELIVERY_V2
                  && headApplicationInput))
          || request->input_source != plan.inputSource || request->input_item_index != plan.inputItemIndex
          || request->input_source_bytes.length != plan.sourceLength || request->store_range_begin != 0
          || request->store_range_end_exclusive != 0 || request->store_rows != nullptr || request->store_row_count != 0
          || plan.sourceLength < 68 || plan.inputOffset < 68
          || plan.inputOffset + plan.inputLength > plan.sourceLength) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      Sha256 reborrowSha;
      reborrowSha.update(reinterpret_cast<const std::uint8_t *>(REBORROW_DOMAIN), sizeof(REBORROW_DOMAIN) - 1);
      const std::uint8_t zero = 0;
      reborrowSha.update(&zero, 1);
      std::array<std::uint8_t, 16> reborrowFields{};
      write32(reborrowFields.data(), request->input_source);
      write32(reborrowFields.data() + 4, request->input_item_index);
      write64(reborrowFields.data() + 8, request->input_source_bytes.length);
      reborrowSha.update(reborrowFields.data(), reborrowFields.size());
      reborrowSha.update(
          request->input_source_bytes.data,
          static_cast<std::size_t>(request->input_source_bytes.length));
      if (reborrowSha.finish() != plan.reborrowDigest) {
        return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
      }
      const auto *payload = request->input_source_bytes.data;
      const auto frameLength = read32(payload + 32);
      if (frameLength != plan.sourceLength - 68) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      Sha256 frameSha;
      frameSha.update(payload + 68, frameLength);
      const auto frameDigest = frameSha.finish();
      Sha256 bodySha;
      bodySha.update(payload + plan.inputOffset, static_cast<std::size_t>(plan.inputLength));
      FIX::InfiniteDeclaredFrameCursor cursor{};
      std::size_t complete = 0;
      if (!std::equal(frameDigest.begin(), frameDigest.end(), payload + 36) || bodySha.finish() != plan.contentDigest
          || FIX::scanInfiniteDeclaredFrame(reinterpret_cast<const char *>(payload + 68), frameLength, cursor, complete)
                 != FIX::InfiniteDeclaredFrameScanResult::Ready
          || complete != frameLength) {
        return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
      }
      const std::string wire(reinterpret_cast<const char *>(payload + 68), frameLength);
      const auto inbound = FIX::InfiniteSessionPlanner::inbound(
          session->profile.beginString,
          session->profile.venueCompId,
          session->profile.participantCompId,
          read32(session->state.data() + 188),
          nonallocatingRecoveryClassificationScratch(
              read32(session->state.data() + 128),
              read64(session->state.data() + 132)),
          nonallocatingRecoveryClassificationScratch(
              read32(session->state.data() + 140),
              read64(session->state.data() + 144)),
          readI64(session->state.data() + 72),
          readI64(plan.state.data() + 88),
          readI64(session->state.data() + 104) == 0 ? readI64(session->state.data() + 72)
                                                    : readI64(session->state.data() + 104),
          readI64(session->state.data() + 120) == 0 ? readI64(session->state.data() + 72)
                                                    : readI64(session->state.data() + 120),
          read64(session->state.data() + 180),
          read32(session->state.data() + 192),
          read64(session->state.data() + 152),
          wire,
          session->dictionaries,
          staticProfile(session->profile));
      const bool gapFillDecision = !plan.applicationDispatch && plan.msgType == "4";
      if (!inbound.identified || !inbound.sequenceValid || !inbound.sequenceFieldsValid || !inbound.identityMatches
          || !inbound.timeMatches || !inbound.sessionTimeMatches || !inbound.dictionaryValid || inbound.resetLogon
          || inbound.disconnected || !inbound.outputs.empty() || inbound.application != plan.applicationDispatch
          || inbound.admin != gapFillDecision || inbound.msgType != plan.msgType
          || inbound.sequence != plan.subjectSequence || inbound.bodyOffset + 68 != plan.inputOffset
          || inbound.bodyLength != plan.inputLength || (!plan.applicationDispatch && !gapFillDecision)) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      const bool sameOccurrenceRedelivery
          = request->decision == IRFQ_INFINITE_APPLICATION_DECISION_SAME_OCCURRENCE_REDELIVERY_V2;
      if (plan.applicationDispatch && !sameOccurrenceRedelivery) {
        irfq_infinite_declarative_action_v2 dispatch{};
        dispatch.kind = IRFQ_INFINITE_ACTION_APPLICATION_DISPATCH_V2;
        if (!copyMessageType(plan.msgType, dispatch.msg_type_length, dispatch.msg_type)) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        dispatch.input_source = plan.inputSource;
        dispatch.input_item_index = plan.inputItemIndex;
        dispatch.sequence_begin = plan.subjectSequence;
        dispatch.sequence_end_exclusive = plan.subjectSequence + 1;
        dispatch.input_offset = plan.inputOffset;
        dispatch.input_length = plan.inputLength;
        std::copy(plan.contentDigest.begin(), plan.contentDigest.end(), dispatch.binding_sha256);
        plan.actions.push_back(dispatch);
      }
      irfq_infinite_declarative_action_v2 disposition{};
      disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
      disposition.disposition = sameOccurrenceRedelivery ? IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2
                                : gapFillDecision ? request->decision == IRFQ_INFINITE_APPLICATION_DECISION_ALLOW_V2
                                                        ? IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2
                                                        : IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2
                                : request->decision == IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2
                                    ? IRFQ_INFINITE_DISPOSITION_DURABLE_CONSUME_V2
                                : plan.msgType == "EC" ? IRFQ_INFINITE_DISPOSITION_PENDING_READ_V2
                                                       : IRFQ_INFINITE_DISPOSITION_PENDING_CORE_V2;
      disposition.input_source = plan.inputSource;
      disposition.input_item_index = plan.inputItemIndex;
      disposition.sequence_begin = plan.subjectSequence;
      disposition.sequence_end_exclusive = plan.subjectSequence + 1;
      disposition.input_offset = 68;
      disposition.input_length = frameLength;
      std::copy(plan.subject.begin(), plan.subject.end(), disposition.binding_sha256);
      disposition.reason_code
          = sameOccurrenceRedelivery ? IRFQ_INFINITE_REASON_SEQUENCE_V2
            : gapFillDecision && request->decision == IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2
                ? IRFQ_INFINITE_REASON_SEQUENCE_V2
            : plan.applicationDispatch && request->decision == IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2
                ? IRFQ_INFINITE_REASON_PROTOCOL_V2
                : IRFQ_INFINITE_REASON_NONE_V2;
      plan.actions.push_back(disposition);
      if (request->decision == IRFQ_INFINITE_APPLICATION_DECISION_REJECT_V2
          && (plan.applicationDispatch || gapFillDecision)) {
        const auto gatewayDispositionId
            = plan.applicationDispatch
                  ? std::string(
                        reinterpret_cast<const char *>(request->gateway_inbound_disposition_id.data),
                        static_cast<std::size_t>(request->gateway_inbound_disposition_id.length))
                  : std::string{};
        const auto reject = gapFillDecision ? FIX::InfiniteSessionPlanner::resendRequest(
                                                  session->profile.beginString,
                                                  session->profile.venueCompId,
                                                  session->profile.participantCompId,
                                                  read32(session->state.data() + 188),
                                                  read64(session->state.data() + 132),
                                                  read64(session->state.data() + 144),
                                                  readI64(plan.state.data() + 88),
                                                  read64(session->state.data() + 152),
                                                  &session->dictionaries,
                                                  &session->staticProfile)
                                            : FIX::InfiniteSessionPlanner::businessReject(
                                                  session->profile.beginString,
                                                  session->profile.venueCompId,
                                                  session->profile.participantCompId,
                                                  read32(session->state.data() + 188),
                                                  read64(session->state.data() + 132),
                                                  read64(session->state.data() + 144),
                                                  readI64(plan.state.data() + 88),
                                                  plan.subjectSequence,
                                                  plan.msgType,
                                                  inbound.businessRejectRefId,
                                                  gatewayDispositionId,
                                                  read64(session->state.data() + 152),
                                                  &session->dictionaries,
                                                  &session->staticProfile);
        plan.output.assign(reject.output.begin(), reject.output.end());
        write64(plan.state.data() + 96, read64(plan.state.data() + 80));
        write64(plan.state.data() + 104, read64(plan.state.data() + 88));
        writeSenderSuccessor(plan.state, reject.nextSenderSequence);
        irfq_infinite_declarative_action_v2 output{};
        output.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
        output.output_class
            = gapFillDecision ? IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2 : IRFQ_INFINITE_OUTPUT_ORIGINAL_APPLICATION_V2;
        output.msg_type_length = 1;
        output.msg_type[0] = gapFillDecision ? '2' : 'j';
        output.sequence_begin = read64(session->state.data() + 132);
        output.sequence_end_exclusive = output.sequence_begin + 1;
        output.output_length = plan.output.size();
        Sha256 outputSha;
        outputSha.update(plan.output.data(), plan.output.size());
        const auto outputDigest = outputSha.finish();
        std::copy(outputDigest.begin(), outputDigest.end(), output.binding_sha256);
        plan.actions.push_back(output);
      }
      plan.pendingStatus = IRFQ_INFINITE_STATUS_READY_V2;
      plan.stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan.state.data(), plan.state.size());
      if (plan.step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
        return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
      }
      ++plan.step;
      const auto status = describePlan(plan, session->profile, outputView, response);
      return status == IRFQ_INFINITE_STATUS_READY_V2 || status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2
                 ? status
                 : failPending(status);
    }
    if (session->pending->pendingStatus == IRFQ_INFINITE_STATUS_NEED_EPOCH_RESET_DECISION_V2) {
      auto &plan = *session->pending;
      if (request->kind != IRFQ_INFINITE_RESUME_EPOCH_RESET_DECISION_V2 || request->subject_sequence != 0
          || !std::equal(std::begin(request->subject_sha256), std::end(request->subject_sha256), plan.subject.begin())
          || (request->decision != IRFQ_INFINITE_EPOCH_RESET_DECISION_START_SAGA_V2
              && request->decision != IRFQ_INFINITE_EPOCH_RESET_DECISION_REJECT_TRIGGER_V2)
          || request->input_source != plan.inputSource || request->input_item_index != plan.inputItemIndex
          || request->input_source_bytes.length != plan.sourceLength || request->store_range_begin != 0
          || request->store_range_end_exclusive != 0 || request->store_rows != nullptr
          || request->store_row_count != 0) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      if (plan.inputSource == IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2) {
        Sha256 reborrowSha;
        reborrowSha.update(reinterpret_cast<const std::uint8_t *>(REBORROW_DOMAIN), sizeof(REBORROW_DOMAIN) - 1);
        const std::uint8_t zero = 0;
        reborrowSha.update(&zero, 1);
        std::array<std::uint8_t, 16> fields{};
        write32(fields.data(), request->input_source);
        write32(fields.data() + 4, request->input_item_index);
        write64(fields.data() + 8, request->input_source_bytes.length);
        reborrowSha.update(fields.data(), fields.size());
        reborrowSha.update(
            request->input_source_bytes.data,
            static_cast<std::size_t>(request->input_source_bytes.length));
        if (reborrowSha.finish() != plan.reborrowDigest || plan.sourceLength < 68) {
          return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
        }
        const auto *payload = request->input_source_bytes.data;
        const auto frameLength = read32(payload + 32);
        if (frameLength != plan.sourceLength - 68) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        Sha256 frameSha;
        frameSha.update(payload + 68, frameLength);
        const auto frameDigest = frameSha.finish();
        FIX::InfiniteDeclaredFrameCursor cursor{};
        std::size_t complete = 0;
        if (!std::equal(frameDigest.begin(), frameDigest.end(), payload + 36)
            || FIX::scanInfiniteDeclaredFrame(
                   reinterpret_cast<const char *>(payload + 68),
                   frameLength,
                   cursor,
                   complete)
                   != FIX::InfiniteDeclaredFrameScanResult::Ready
            || complete != frameLength) {
          return failPending(IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
        }
        const std::string held(reinterpret_cast<const char *>(payload + 68), frameLength);
        const auto inbound = FIX::InfiniteSessionPlanner::inbound(
            session->profile.beginString,
            session->profile.venueCompId,
            session->profile.participantCompId,
            read32(session->state.data() + 188),
            nonallocatingRecoveryClassificationScratch(
                read32(session->state.data() + 128),
                read64(session->state.data() + 132)),
            nonallocatingRecoveryClassificationScratch(
                read32(session->state.data() + 140),
                read64(session->state.data() + 144)),
            readI64(session->state.data() + 72),
            readI64(plan.state.data() + 88),
            readI64(session->state.data() + 104),
            readI64(session->state.data() + 120),
            read64(session->state.data() + 180),
            read32(session->state.data() + 192),
            read64(session->state.data() + 152),
            held,
            session->dictionaries,
            staticProfile(session->profile));
        if (!inbound.resetLogon || inbound.msgType != "A" || inbound.sequence != plan.classifiedSequence) {
          return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
        }
        irfq_infinite_declarative_action_v2 disposition{};
        disposition.kind = IRFQ_INFINITE_ACTION_INBOUND_PROTOCOL_DISPOSITION_V2;
        disposition.disposition = request->decision == IRFQ_INFINITE_EPOCH_RESET_DECISION_START_SAGA_V2
                                      ? IRFQ_INFINITE_DISPOSITION_PENDING_RESET_LOGON_V2
                                      : IRFQ_INFINITE_DISPOSITION_DURABLE_NO_CONSUME_V2;
        disposition.input_source = IRFQ_INFINITE_INPUT_PREPARE_PAYLOAD_V2;
        disposition.sequence_begin = plan.classifiedSequence;
        disposition.sequence_end_exclusive = plan.classifiedSequence + 1;
        disposition.input_offset = 68;
        disposition.input_length = frameLength;
        std::copy(plan.subject.begin(), plan.subject.end(), disposition.binding_sha256);
        disposition.reason_code = request->decision == IRFQ_INFINITE_EPOCH_RESET_DECISION_REJECT_TRIGGER_V2
                                      ? IRFQ_INFINITE_REASON_RESET_REJECTED_V2
                                      : IRFQ_INFINITE_REASON_NONE_V2;
        plan.actions.push_back(disposition);
        if (request->decision == IRFQ_INFINITE_EPOCH_RESET_DECISION_REJECT_TRIGGER_V2) {
          const bool directRecovery = read32(session->state.data() + 220) == RECOVERY_RESEND_REQUEST;
          const bool senderExhausted = read32(session->state.data() + 128) == IRFQ_INFINITE_SEQUENCE_EXHAUSTED_V2;
          if (!senderExhausted) {
            const auto senderSequence = nonallocatingRecoveryClassificationScratch(
                read32(session->state.data() + 128),
                read64(session->state.data() + 132));
            const auto logout = FIX::InfiniteSessionPlanner::logout(
                session->profile.beginString,
                session->profile.venueCompId,
                session->profile.participantCompId,
                inbound.heartbeatSeconds,
                senderSequence,
                nonallocatingRecoveryClassificationScratch(
                    read32(session->state.data() + 140),
                    read64(session->state.data() + 144)),
                readI64(plan.state.data() + 88),
                "Reset rejected",
                read64(session->state.data() + 152),
                &session->dictionaries,
                &session->staticProfile);
            plan.output.assign(logout.output.begin(), logout.output.end());
            write64(plan.state.data() + 96, read64(plan.state.data() + 80));
            write64(plan.state.data() + 104, read64(plan.state.data() + 88));
            writeSenderSuccessor(plan.state, logout.nextSenderSequence);
            irfq_infinite_declarative_action_v2 output{};
            output.kind = IRFQ_INFINITE_ACTION_OUTPUT_FRAME_V2;
            output.output_class = IRFQ_INFINITE_OUTPUT_SESSION_ADMIN_V2;
            output.msg_type_length = 1;
            output.msg_type[0] = '5';
            output.sequence_begin = senderSequence;
            output.sequence_end_exclusive = senderSequence + 1;
            output.output_length = plan.output.size();
            Sha256 outputSha;
            outputSha.update(plan.output.data(), plan.output.size());
            const auto outputDigest = outputSha.finish();
            std::copy(outputDigest.begin(), outputDigest.end(), output.binding_sha256);
            plan.actions.push_back(output);
          }
          if (!directRecovery) {
            write32(
                plan.state.data() + 188,
                session->profile.heartbeatMode == 1 ? session->profile.configuredHeartbeat : 0);
            write64(plan.state.data() + 180, SESSION_FLAG_ENABLED | UINT64_C(256));
            write32(plan.state.data() + 308, IRFQ_INFINITE_REASON_RESET_REJECTED_V2);
          }
          irfq_infinite_declarative_action_v2 disconnect{};
          disconnect.kind = IRFQ_INFINITE_ACTION_DISCONNECT_V2;
          disconnect.reason_code = IRFQ_INFINITE_REASON_RESET_REJECTED_V2;
          plan.actions.push_back(disconnect);
        }
      } else if (plan.inputSource != IRFQ_INFINITE_INPUT_NONE_V2) {
        return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
      }
      if (request->decision == IRFQ_INFINITE_EPOCH_RESET_DECISION_START_SAGA_V2) {
        irfq_infinite_declarative_action_v2 trigger{};
        trigger.kind = IRFQ_INFINITE_ACTION_RESET_TRIGGER_V2;
        trigger.disposition = plan.inputSource == IRFQ_INFINITE_INPUT_NONE_V2 ? 2 : 1;
        std::copy(plan.subject.begin(), plan.subject.end(), trigger.binding_sha256);
        plan.actions.push_back(trigger);
      }
      plan.pendingStatus = IRFQ_INFINITE_STATUS_READY_V2;
      plan.stateDigest = domainDigest(NATIVE_STATE_DOMAIN, plan.state.data(), plan.state.size());
      if (plan.step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
        return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
      }
      ++plan.step;
      const auto status = describePlan(plan, session->profile, outputView, response);
      return status == IRFQ_INFINITE_STATUS_READY_V2 || status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2
                 ? status
                 : failPending(status);
    }
    if (request->kind != IRFQ_INFINITE_RESUME_OUTPUT_V2 || request->decision != 0 || request->subject_sequence != 0
        || nonzero(request->subject_sha256, 32) || request->input_source != IRFQ_INFINITE_INPUT_NONE_V2
        || request->input_item_index != 0 || request->input_source_bytes.length != 0 || request->store_range_begin != 0
        || request->store_range_end_exclusive != 0 || request->store_rows != nullptr || request->store_row_count != 0
        || session->pending->output.empty()) {
      return failPending(IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (outputView.output.capacity < session->pending->output.size()) {
      const auto status = describePlan(*session->pending, session->profile, outputView, response);
      return status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2 ? status : failPending(status);
    }
    if (session->pending->step >= IRFQ_INFINITE_MAX_RESUME_STEPS_V2) {
      return failPending(IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    ++session->pending->step;
    const auto status = describePlan(*session->pending, session->profile, outputView, response);
    return status == IRFQ_INFINITE_STATUS_READY_V2 || status == IRFQ_INFINITE_STATUS_NEED_OUTPUT_V2
               ? status
               : failPending(status);
  } catch (...) {
    return failPending(IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
}

extern "C" irfq_infinite_status_v2 irfq_infinite_apply_committed_v2(
    irfq_infinite_session_v2 *session,
    const irfq_infinite_apply_committed_request_v2 *request,
    irfq_infinite_operation_response_v2 *response) noexcept {
  try {
    const auto envelope = validateEnvelope(request, response);
    if (envelope != IRFQ_INFINITE_STATUS_OK_V2) {
      return envelope;
    }
    if (session == nullptr) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->terminal) {
      return publish(response, IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    if (!session->pending || !session->pending->materialized || request->prepare_id.high != session->pending->id.high
        || request->prepare_id.low != session->pending->id.low) {
      return publish(response, IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    if (request->result_revision != session->pending->resultRevision) {
      return publish(response, IRFQ_INFINITE_STATUS_REVISION_MISMATCH_V2);
    }
    if (!std::equal(
            std::begin(request->native_state_sha256),
            std::end(request->native_state_sha256),
            session->pending->stateDigest.begin())) {
      return publish(response, IRFQ_INFINITE_STATUS_DIGEST_MISMATCH_V2);
    }
    session->state = session->pending->state;
    session->epoch = session->pending->resultEpoch;
    session->revision = session->pending->resultRevision;
    session->pending.reset();
    response->cache_revision = session->revision;
    return publish(response, IRFQ_INFINITE_STATUS_OK_V2);
  } catch (...) {
    return publish(response, IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
}

extern "C" irfq_infinite_status_v2 irfq_infinite_abort_v2(
    irfq_infinite_session_v2 *session,
    const irfq_infinite_abort_request_v2 *request,
    irfq_infinite_operation_response_v2 *response) noexcept {
  try {
    const auto envelope = validateEnvelope(request, response);
    if (envelope != IRFQ_INFINITE_STATUS_OK_V2) {
      return envelope;
    }
    if (session == nullptr) {
      return publish(response, IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2);
    }
    if (session->terminal) {
      return publish(response, IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    if (!session->pending || request->prepare_id.high != session->pending->id.high
        || request->prepare_id.low != session->pending->id.low) {
      return publish(response, IRFQ_INFINITE_STATUS_STALE_PLAN_V2);
    }
    session->pending.reset();
    response->cache_revision = session->revision;
    return publish(response, IRFQ_INFINITE_STATUS_OK_V2);
  } catch (...) {
    return publish(response, IRFQ_INFINITE_STATUS_INTERNAL_ERROR_V2);
  }
}

extern "C" irfq_infinite_status_v2 irfq_infinite_destroy_v2(irfq_infinite_session_v2 *session) noexcept {
  if (session == nullptr) {
    return IRFQ_INFINITE_STATUS_INVALID_ARGUMENT_V2;
  }
  delete session;
  return IRFQ_INFINITE_STATUS_OK_V2;
}
