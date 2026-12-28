#include "msgbase/squish_base.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "config/text_util.hpp"
#include "msgbase/byte_order.hpp"
#include "msgbase/file_lock.hpp"
#include "msgbase/info_format.hpp"

namespace amberedit::msgbase {

namespace {

using bytes::readI16;
using bytes::readU16;
using bytes::readU32;
using bytes::writeU16;
using bytes::writeU32;

constexpr uint32_t kFrameId = 0xafae4453u;
constexpr size_t kBaseHeaderSize = 256;
constexpr size_t kFrameHeaderSize = 28;
constexpr size_t kIndexRecordSize = 12;
/// The message header inside a frame: 4 + 36 + 36 + 72 + 8 + 8 + 4 + 4 + 2 +
/// 4 + 36 + 4 + 20.
constexpr size_t kMessageHeaderSize = 238;

constexpr uint16_t kFrameNormal = 0;
constexpr uint16_t kFrameFree = 1;
constexpr uint16_t kFrameUpdate = 3;

/// The attribute bit saying that the frame's `umsgid` field is filled in.
/// SQFIX rebuilds a lost index out of it, so a message written without it is a
/// message that cannot be recovered.
constexpr uint32_t kAttrHasUid = 0x00020000u;
constexpr uint32_t kAttrRead = 0x00000004u;

/// `MSGSEEN` — the bit a reader sets on a message it has shown, which is what
/// the message list goes by. It is not one of the message's own attributes and is
/// deliberately kept out of `RawHeader::attributes`: it belongs to this system
/// rather than to the message, and it travels in `RawHeader::seen` with JAM's
/// TimesRead and the Fido *.msg word, which say the same thing in a field.
constexpr uint32_t kAttrSeen = 0x00080000u;

/// The high bit of an index record's hash, mirroring the READ attribute so
/// that "has this been read" can be answered from the index alone.
constexpr uint32_t kHashRead = 0x80000000u;

/// The base's own name in the area header, eighty bytes at offset 24. Nothing
/// in AmberEdit reads it; SQFIX and the husky tools do, which is why an area
/// created here fills it in.
constexpr size_t kBaseNameSize = 80;

constexpr size_t kFromSize = 36;
constexpr size_t kToSize = 36;
constexpr size_t kSubjectSize = 72;
constexpr size_t kFtscDateSize = 20;
constexpr size_t kMaxReplies = 9;

/// The hash of the To: name an index record carries, hashpjw as the Squish
/// format defines it. Only A-Z are folded: the specification says the
/// locale-dependent `tolower` it once used is deprecated and recommends exactly
/// this, and it is what every base written under the C locale already holds.
uint32_t squishHash(std::string_view name) {
    uint32_t hash = 0;
    for (const char ch : name) {
        const auto folded = static_cast<unsigned char>(config::text::asciiLower(ch));
        hash = (hash << 4) + folded;
        if (const uint32_t high = hash & 0xf0000000u) {
            hash |= high >> 24;
            hash |= high;
        }
    }
    return hash & 0x7fffffffu;
}

void decodeAddress(const unsigned char* field, domain::FtnAddress& out) {
    out.zone = readU16(field);
    out.net = readU16(field + 2);
    out.node = readU16(field + 4);
    out.point = readU16(field + 6);
}

void encodeAddress(unsigned char* field, const domain::FtnAddress& address) {
    writeU16(field, address.zone);
    writeU16(field + 2, address.net);
    writeU16(field + 4, address.node);
    writeU16(field + 6, address.point);
}

void decodeMessageHeader(const unsigned char* raw, RawHeader& out) {
    const uint32_t attributes = readU32(raw);
    // `Cfm` is not in this word in any base: FSC-0053 keeps it in the message's
    // own `FLAGS` line, which the adapter above reads. So a word that happens to
    // carry the bit is a word some other program used it for, and it is taken
    // off here rather than shown as an attribute nothing wrote.
    out.attributes = attributes & ~kAttrSeen & ~domain::attr::kConfirmReceipt;
    out.seen = (attributes & kAttrSeen) != 0;
    out.from = fromFixedField(raw + 4, kFromSize);
    out.to = fromFixedField(raw + 40, kToSize);
    out.subject = fromFixedField(raw + 76, kSubjectSize);
    decodeAddress(raw + 148, out.origAddr);
    decodeAddress(raw + 156, out.destAddr);
    out.written = fromDosStamp(readU16(raw + 164), readU16(raw + 166));
    out.arrived = fromDosStamp(readU16(raw + 168), readU16(raw + 170));
    out.utcOffsetMinutes = readI16(raw + 172);
    out.replyTo = readU32(raw + 174);
    for (size_t i = 0; i < kMaxReplies; ++i) {
        const uint32_t uid = readU32(raw + 178 + (i * 4));
        if (uid != 0) out.replies.push_back(uid);
    }
    // A tosser that wrote only the ASCII date leaves the packed stamp empty.
    // Reading it back from the field FTS-0001 defines is the difference between
    // a date and a row of zeroes; the packed one has the last word where both
    // are there.
    if (!out.written.isValid()) {
        out.written = parseFtscDate(fromFixedField(raw + 218, kFtscDateSize));
    }
}

void encodeMessageHeader(unsigned char* raw, const RawHeader& header, uint32_t uid) {
    std::memset(raw, 0, kMessageHeaderSize);
    // The UMSGID goes in the frame as well as in the index, and the bit that
    // says so goes with it. `seen` is the other bit that is not in the
    // attributes word above: decodeMessageHeader() takes it out of there and
    // this puts it back, so the two are exact opposites of one another.
    //
    // And `Cfm` goes nowhere near it, for the reason decodeMessageHeader() does
    // not read it: the `FLAGS` line the message carries is where it stands, and
    // a bit of our own in a stored word would be a word no other reader agrees
    // with.
    writeU32(raw, (header.attributes & ~domain::attr::kConfirmReceipt) | kAttrHasUid |
                      (header.seen ? kAttrSeen : 0));
    toFixedField(raw + 4, kFromSize, header.from);
    toFixedField(raw + 40, kToSize, header.to);
    toFixedField(raw + 76, kSubjectSize, header.subject);
    encodeAddress(raw + 148, header.origAddr);
    encodeAddress(raw + 156, header.destAddr);

    uint16_t date = 0;
    uint16_t time = 0;
    toDosStamp(header.written, &date, &time);
    writeU16(raw + 164, date);
    writeU16(raw + 166, time);
    toDosStamp(header.arrived, &date, &time);
    writeU16(raw + 168, date);
    writeU16(raw + 170, time);
    writeU16(raw + 172, static_cast<uint16_t>(header.utcOffsetMinutes));

    writeU32(raw + 174, header.replyTo);
    for (size_t i = 0; i < std::min(kMaxReplies, header.replies.size()); ++i) {
        writeU32(raw + 178 + (i * 4), header.replies[i]);
    }
    writeU32(raw + 214, uid);
    toFixedField(raw + 218, kFtscDateSize, ftscDate(header.written));
}

/// What the control block occupies in a frame: the lines and the NUL closing
/// them, which Squish has always counted in the length — what reads it back
/// expects a string. Nothing at all where there are no control lines.
uint32_t controlBlockLength(const std::string& control) {
    return static_cast<uint32_t>(control.empty() ? 0 : control.size() + 1);
}

/// The area header of a base of no messages, as it is written into a new .sqd.
std::array<unsigned char, kBaseHeaderSize> emptyAreaHeader(const std::string& path) {
    std::array<unsigned char, kBaseHeaderSize> raw{};
    writeU16(raw.data(), static_cast<uint16_t>(kBaseHeaderSize));
    // The first UMSGID handed out. Zero would be no UID at all — the value
    // `indexOfUid()` answers nothing to — so the numbering starts at one.
    writeU32(raw.data() + 20, 1);
    toFixedField(raw.data() + 24, kBaseNameSize, path);
    // Where the frames would begin, which for a base of no messages is where
    // the header ends. It is the one field readBaseHeader() refuses a zero in:
    // a file of zeroes is exactly what a tosser that died mid-creation leaves,
    // and telling that from an area deliberately made empty is the point of it.
    writeU32(raw.data() + 120, static_cast<uint32_t>(kBaseHeaderSize));
    writeU16(raw.data() + 130, static_cast<uint16_t>(kFrameHeaderSize));
    return raw;
}

/// Whether the .sqd at `path` is an area header and nothing else: 256 bytes of
/// file, and a header that reads as a Squish one standing over no frames.
///
/// The length is half the answer and the header is the other half. A file of
/// 256 zeroes is the size of an empty base and is what a tosser that died
/// between creating the area and filling it in leaves — `readBaseHeader()`
/// refuses one, and so does this. The counts are read as well as the offsets:
/// a header claiming messages over a file with no room for a frame is a base
/// that lost its frames rather than one that never had any, and that is not a
/// base to write beside.
bool isEmptyAreaHeader(const std::string& path) {
    BinaryFile data;
    if (!data.open(path, /*wantWritable=*/false)) return false;
    if (data.size() != static_cast<int64_t>(kBaseHeaderSize)) return false;

    std::array<unsigned char, kBaseHeaderSize> raw{};
    if (const auto io = data.readAt(0, raw.data(), raw.size()); io.failed()) return false;

    return readU16(raw.data()) == kBaseHeaderSize &&        // the header's length
           readU32(raw.data() + 4) == 0 &&                  // messages
           readU32(raw.data() + 8) == 0 &&                  // the highest of them
           readU32(raw.data() + 120) == kBaseHeaderSize &&  // where frames would begin
           readU16(raw.data() + 130) == kFrameHeaderSize;   // Squish version one
}

}  // namespace

tl::expected<void, ErrorPtr> SquishBase::open(const std::string& path, bool echo,
                                              uint16_t /*defaultZone*/) {
    close();
    echo_ = echo;

    // With the errno the attempt left behind: missing and refused are two
    // different things to do about, and the path says neither. A base that is
    // only readable is not a failure — BinaryFile falls back to O_RDONLY — so a
    // file reaching one of these branches would not open at all.
    if (!data_.open(path + ".sqd", true)) {
        return failure("cannot open " + path + ".sqd: " + std::strerror(errno));
    }
    // The index is opened the same way round as the data file: a base that can
    // only be read must not look half writable. The sentence is built before
    // the close, which has an errno of its own to leave behind — and it names
    // the .sqd that opened, because an index refusing beside a data file that
    // opens is a base with a piece gone rather than a base that is not there.
    if (!index_file_.open(path + ".sqi", data_.writable())) {
        auto reason = "the base is incomplete: cannot open " + path + ".sqi: " +
                      std::strerror(errno) + ", while " + path + ".sqd opens";
        close();
        return failure(std::move(reason));
    }
    if (auto read = reload(); !read) {
        auto reason = std::move(read).error();
        close();
        return tl::make_unexpected(std::move(reason));
    }
    return {};
}

void SquishBase::close() {
    data_.close();
    index_file_.close();
    base_ = BaseHeader{};
    index_.clear();
    forgetFreeChain();
    frameHeaderSize_ = static_cast<uint16_t>(kFrameHeaderSize);
}

tl::expected<void, ErrorPtr> SquishBase::create(const std::string& path) {
    close();
    return makeFiles(path, /*keepExisting=*/false);
}

tl::expected<bool, ErrorPtr> SquishBase::completeIfEmpty(const std::string& path) {
    const std::string dataPath = path + ".sqd";
    const std::string indexPath = path + ".sqi";

    std::error_code ec;
    const bool hasData = std::filesystem::exists(dataPath, ec);
    ec.clear();
    const bool hasIndex = std::filesystem::exists(indexPath, ec);

    // Nothing of it at the path is not this call's business — there is no base
    // to complete and nothing to judge empty by — and neither is one that is
    // all there.
    if (!hasData && !hasIndex) return false;
    if (hasData && hasIndex) return true;

    // The .sqd is the header and the frames behind it, so an area header over
    // no frames is the whole of an empty base; the .sqi is one record per
    // message, so an empty one is a file of no bytes. Either standing alone in
    // that state is a base that was interrupted on its way into being, and the
    // file that is not there took nothing with it.
    if (hasData && !isEmptyAreaHeader(dataPath)) return false;
    if (hasIndex && !isEmptyFile(indexPath)) return false;

    if (auto made = makeFiles(path, /*keepExisting=*/true); !made) {
        return tl::make_unexpected(std::move(made).error());
    }
    return true;
}

tl::expected<void, ErrorPtr> SquishBase::makeFiles(const std::string& path,
                                                   bool keepExisting) {
    const std::string dataPath = path + ".sqd";
    const std::string indexPath = path + ".sqi";

    // Whatever this call has made, taken back again when a later step fails.
    // What this call made, and never a path that was already taken: the creates
    // are O_EXCL, so a file on this list is one that was not there a moment
    // ago, and the file a half-made base still has is left exactly where it
    // stands.
    std::vector<std::string> made;
    const auto giveBack = [&made] {
        for (const std::string& file : made) {
            std::error_code ec;
            std::filesystem::remove(file, ec);
        }
    };

    std::error_code ec;
    // The .sqd is what probeType() looks for, so it is made last of the two: a
    // creation interrupted between them leaves an .sqi nothing claims rather
    // than a Squish base with no index, which is the half that reads as broken.
    if (!keepExisting || !std::filesystem::exists(indexPath, ec)) {
        BinaryFile index;
        if (!index.create(indexPath)) {
            // The errno the create left behind: "permission denied" or "no such
            // directory" is what the user has to act on, and it is the half of
            // the message that a bare path cannot say.
            return failure("cannot create " + indexPath + ": " + std::strerror(errno));
        }
        // Empty, and deliberately: the index holds one record per message, and
        // there are none.
        made.push_back(indexPath);
        index.close();
    }

    ec.clear();
    if (!keepExisting || !std::filesystem::exists(dataPath, ec)) {
        BinaryFile data;
        if (!data.create(dataPath)) {
            auto reason = "cannot create " + dataPath + ": " + std::strerror(errno);
            giveBack();
            return failure(std::move(reason));
        }
        made.push_back(dataPath);

        const std::array<unsigned char, kBaseHeaderSize> raw = emptyAreaHeader(path);
        if (const auto io = data.writeAt(0, raw.data(), raw.size()); io.failed()) {
            auto reason = "cannot write the area header of " + dataPath;
            data.close();
            giveBack();
            return failure(std::move(reason) + ": " + io.message());
        }
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::readBaseHeader() {
    std::array<unsigned char, kBaseHeaderSize> raw{};
    if (const auto io = data_.readAt(0, raw.data(), raw.size()); io.failed()) {
        return failure("cannot read the area header of " + data_.path() + ": " +
                       io.message());
    }

    const uint16_t headerLength = readU16(raw.data());
    base_.messageCount = readU32(raw.data() + 4);
    base_.highMessage = readU32(raw.data() + 8);
    base_.skipMessages = readU32(raw.data() + 12);
    base_.highWater = readU32(raw.data() + 16);
    base_.nextUid = readU32(raw.data() + 20);
    base_.firstFrame = readU32(raw.data() + 104);
    base_.lastFrame = readU32(raw.data() + 108);
    base_.firstFree = readU32(raw.data() + 112);
    base_.lastFree = readU32(raw.data() + 116);
    base_.endFrame = readU32(raw.data() + 120);
    base_.maxMessages = readU32(raw.data() + 124);
    base_.keepDays = readU16(raw.data() + 128);
    frameHeaderSize_ = readU16(raw.data() + 130);

    // The same checks smapi refuses a base on. They are worth making: every
    // offset below is trusted afterwards, and a header that fails these is not
    // a Squish base at all — most often it is a file of zeroes left by a
    // tosser that died between creating the area and filling it in.
    const bool sane =
        headerLength >= kBaseHeaderSize && headerLength < 1024 &&
        base_.messageCount == base_.highMessage && base_.messageCount <= base_.nextUid &&
        base_.endFrame != 0 && base_.firstFrame <= base_.endFrame &&
        base_.lastFrame <= base_.endFrame && base_.firstFree <= base_.endFrame &&
        base_.lastFree <= base_.endFrame;
    if (!sane) {
        return failure("the area header of " + data_.path() +
                       " is not a valid Squish header");
    }
    // The format says to take the frame header's length from the header rather
    // than from a constant, and that anything but 28 means a version this is
    // not: refusing it is the only honest answer, since every offset in a frame
    // is measured from it.
    if (frameHeaderSize_ != kFrameHeaderSize) {
        return failure(data_.path() + " states a frame header of " +
                       std::to_string(frameHeaderSize_) +
                       " bytes: this is not Squish version one");
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::writeBaseHeader() {
    // Read-modify-write rather than build from scratch: the header holds the
    // base's name and a hundred reserved bytes that are not ours, and a
    // message added by a reader is no reason to drop them.
    std::array<unsigned char, kBaseHeaderSize> raw{};
    if (const auto io = data_.readAt(0, raw.data(), raw.size()); io.failed()) {
        return failure("cannot re-read the area header of " + data_.path() + ": " +
                       io.message());
    }
    writeU32(raw.data() + 4, base_.messageCount);
    writeU32(raw.data() + 8, base_.highMessage);
    writeU32(raw.data() + 16, base_.highWater);
    writeU32(raw.data() + 20, base_.nextUid);
    writeU32(raw.data() + 104, base_.firstFrame);
    writeU32(raw.data() + 108, base_.lastFrame);
    writeU32(raw.data() + 112, base_.firstFree);
    writeU32(raw.data() + 116, base_.lastFree);
    writeU32(raw.data() + 120, base_.endFrame);

    if (const auto io = data_.writeAt(0, raw.data(), raw.size()); io.failed()) {
        return failure("cannot write the area header of " + data_.path() + ": " +
                       io.message());
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::loadIndex() {
    index_.clear();
    const int64_t size = index_file_.size();
    if (size < 0) {
        return failure("cannot size " + index_file_.path());
    }

    // The header states how many messages there are and the index file may be
    // longer than that — Squish grows it 64 records at a time — or, in a base
    // left half written, shorter. What can be read is what there is.
    const auto stored =
        static_cast<uint32_t>(static_cast<uint64_t>(size) / kIndexRecordSize);
    const uint32_t wanted = std::min(base_.messageCount, stored);

    std::vector<unsigned char> raw(static_cast<size_t>(wanted) * kIndexRecordSize);
    if (!raw.empty() && index_file_.readAt(0, raw.data(), raw.size()).failed()) {
        return failure("cannot read " + index_file_.path());
    }

    index_.reserve(wanted);
    for (uint32_t i = 0; i < wanted; ++i) {
        const unsigned char* record =
            raw.data() + (static_cast<size_t>(i) * kIndexRecordSize);
        IndexEntry entry;
        entry.offset = readU32(record);
        entry.uid = readU32(record + 4);
        entry.hash = readU32(record + 8);
        index_.push_back(entry);
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::reload() {
    // What this driver held of the free chain it held of the base as it stood;
    // a tosser may have deleted a message since, and the chain on the disk is
    // the only one that counts.
    forgetFreeChain();

    auto read = readBaseHeader();
    if (!read) return tl::make_unexpected(std::move(read).error());
    return loadIndex();
}

tl::expected<void, ErrorPtr> SquishBase::readFrame(uint32_t offset, Frame& out) const {
    if (offset < kBaseHeaderSize || offset >= base_.endFrame) {
        return failure("frame offset " + std::to_string(offset) + " is outside " +
                       data_.path());
    }
    std::array<unsigned char, kFrameHeaderSize> raw{};
    if (const auto io = data_.readAt(offset, raw.data(), raw.size()); io.failed()) {
        return failure("cannot read the frame at " + std::to_string(offset) + ": " +
                       io.message());
    }
    if (readU32(raw.data()) != kFrameId) {
        return failure("no frame at " + std::to_string(offset) + " in " + data_.path());
    }
    out.next = readU32(raw.data() + 4);
    out.prev = readU32(raw.data() + 8);
    out.frameLength = readU32(raw.data() + 12);
    out.messageLength = readU32(raw.data() + 16);
    out.controlLength = readU32(raw.data() + 20);
    out.type = readU16(raw.data() + 24);
    return {};
}

void SquishBase::encodeFrame(unsigned char* raw, const Frame& frame) const {
    writeU32(raw, kFrameId);
    writeU32(raw + 4, frame.next);
    writeU32(raw + 8, frame.prev);
    writeU32(raw + 12, frame.frameLength);
    writeU32(raw + 16, frame.messageLength);
    writeU32(raw + 20, frame.controlLength);
    writeU16(raw + 24, frame.type);
    writeU16(raw + 26, 0);
}

tl::expected<void, ErrorPtr> SquishBase::writeFrame(uint32_t offset, const Frame& frame) {
    if (offset < kBaseHeaderSize) {
        return failure("refusing to write a frame over the area header");
    }
    std::array<unsigned char, kFrameHeaderSize> raw{};
    encodeFrame(raw.data(), frame);
    if (const auto io = data_.writeAt(offset, raw.data(), raw.size()); io.failed()) {
        return failure("cannot write the frame at " + std::to_string(offset) + ": " +
                       io.message());
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::setFrameNext(uint32_t offset, uint32_t value) {
    Frame frame;
    auto done = readFrame(offset, frame);
    if (!done) return tl::make_unexpected(std::move(done).error());
    frame.next = value;
    return writeFrame(offset, frame);
}

tl::expected<void, ErrorPtr> SquishBase::setFramePrev(uint32_t offset, uint32_t value) {
    Frame frame;
    auto done = readFrame(offset, frame);
    if (!done) return tl::make_unexpected(std::move(done).error());
    frame.prev = value;
    return writeFrame(offset, frame);
}

tl::expected<void, ErrorPtr> SquishBase::read(uint32_t index, RawMessage& out,
                                              bool withText) const {
    if (index == 0 || index > count()) {
        return failure("message " + std::to_string(index) + " is not in the area");
    }
    const IndexEntry& entry = index_[index - 1];
    if (entry.offset == 0) {
        // Somebody else is in the middle of replacing this message: the index
        // record is blanked for as long as that lasts.
        return failure("message " + std::to_string(index) +
                       " is being written by another task");
    }

    Frame frame;
    auto done = readFrame(entry.offset, frame);
    if (!done) return tl::make_unexpected(std::move(done).error());
    if (frame.type == kFrameUpdate) {
        return failure("message " + std::to_string(index) +
                       " is being updated by another task");
    }
    if (frame.type != kFrameNormal || frame.messageLength < kMessageHeaderSize) {
        return failure("the frame of message " + std::to_string(index) +
                       " holds no message");
    }

    std::array<unsigned char, kMessageHeaderSize> raw{};
    if (const auto io =
            data_.readAt(entry.offset + frameHeaderSize_, raw.data(), raw.size());
        io.failed()) {
        return failure("cannot read the header of message " + std::to_string(index) +
                       ": " + io.message());
    }
    out.header = RawHeader{};
    decodeMessageHeader(raw.data(), out.header);

    const uint32_t body = frame.messageLength - static_cast<uint32_t>(kMessageHeaderSize);
    const uint32_t controlLength = std::min(frame.controlLength, body);
    out.storedBytes = body;
    const uint64_t controlAt = entry.offset + frameHeaderSize_ + kMessageHeaderSize;

    out.control.clear();
    if (controlLength != 0) {
        std::string block(controlLength, '\0');
        if (const auto io = data_.readAt(controlAt, &block[0], block.size());
            io.failed()) {
            return failure("cannot read the control block of message " +
                           std::to_string(index) + ": " + io.message());
        }
        out.control = controlBlockToKludges(block);
    }

    // The XMSG has words for the zones and the points, and a tosser is at
    // liberty to leave them at zero and let the kludges say it — which is how
    // netmail written under FSC-0004 usually arrives. Read here rather than
    // above the driver so that a message list, which reads the control block
    // for the charset regardless, shows the same address the reader does.
    completeAddresses(out.header, out.control);

    const uint32_t textLength = body - controlLength;
    const uint64_t textAt = controlAt + controlLength;

    out.text.clear();
    if (withText) {
        if (textLength != 0) {
            out.text.assign(textLength, '\0');
            if (const auto io = data_.readAt(textAt, &out.text[0], out.text.size());
                io.failed()) {
                return failure("cannot read the text of message " +
                               std::to_string(index) + ": " + io.message());
            }
            // Some writers count the terminating NUL in the message length.
            while (!out.text.empty() && out.text.back() == '\0') out.text.pop_back();
        }
    }

    // An XMSG has words for the whole of both addresses, and a tosser writing
    // an echo is at liberty to leave the sender's at zero — the message is a
    // broadcast, and the origin line is where it says who wrote it.
    if (echo_ && !out.header.origAddr.isValid()) {
        std::string tail;
        if (!withText) tail = textTail(textAt, textLength);
        completeEchoSender(out.header, out.control, withText ? out.text : tail);
    }
    return {};
}

std::string SquishBase::textTail(uint64_t at, uint32_t length) const {
    if (length == 0) return {};
    const auto want = static_cast<uint32_t>(std::min<uint64_t>(length, kOriginTailBytes));
    std::string tail(want, '\0');
    if (data_.readAt(at + length - want, &tail[0], want).failed()) return {};
    while (!tail.empty() && tail.back() == '\0') tail.pop_back();
    return tail;
}

domain::MessageInfo SquishBase::info(uint32_t index) const {
    domain::MessageInfo out;
    if (index == 0 || index > count()) return out;

    const IndexEntry& entry = index_[index - 1];
    Frame frame;
    if (entry.offset == 0 || !readFrame(entry.offset, frame)) return out;

    std::array<unsigned char, kMessageHeaderSize> raw{};
    if (data_.readAt(entry.offset + frameHeaderSize_, raw.data(), raw.size()).failed()) {
        return out;
    }
    RawHeader header;
    decodeMessageHeader(raw.data(), header);

    // Where the base is stands in the Msgbase field below, in the column every
    // other value lines up in; the title says which message of how many.
    out.title =
        "Squish message " + std::to_string(index) + " of " + std::to_string(count());

    // The two halves of the body, where the frame says they are. The lengths
    // are the ones read() works from, the frame's own being the only word on
    // the subject there is.
    const auto headerSize = static_cast<uint32_t>(kMessageHeaderSize);
    const uint32_t body =
        frame.messageLength >= headerSize ? frame.messageLength - headerSize : 0;
    const uint32_t controlLength = std::min(frame.controlLength, body);
    const uint32_t textLength = body - controlLength;
    const uint64_t controlAt = entry.offset + frameHeaderSize_ + kMessageHeaderSize;

    // The stamps as the date they stand for and as the dword they are packed
    // into — the two DOS words as one number, the way every FTN tool has
    // printed an XMSG stamp: a stamp a tosser left empty is exactly what an
    // info report is opened to find out.
    const auto packed = [&raw](size_t at) {
        return " (" + report::hex(readU32(raw.data() + at)) + ")";
    };

    // All nine slots, the empty ones included: which of them a message uses is
    // the thing being looked at, and a list of the non-zero ones would not say.
    std::string replies;
    for (size_t i = 0; i < kMaxReplies; ++i) {
        if (i != 0) replies += ", ";
        replies += std::to_string(readU32(raw.data() + 178 + (i * 4)));
    }

    // The fields, in the order and under the names GoldED+ prints them, so that
    // a report read here and one read there are the same report.
    domain::MessageInfoBlock message;
    message.fields = {
        report::field("Msgbase", data_.path()),
        report::textField("From", header.from),
        report::textField("To", header.to),
        report::textField("Subject", header.subject),
        report::textField("DateTime", fromFixedField(raw.data() + 218, kFtscDateSize)),
        report::field("OrigAddr", report::address(header.origAddr)),
        report::field("DestAddr", report::address(header.destAddr)),
        report::field("Umsgid", std::to_string(readU32(raw.data() + 214))),
        report::field("Reply", std::to_string(header.replyTo)),
        report::field("See", replies),
        report::field("Attr", report::hex(header.attributes) + " (" +
                                  report::bits(header.attributes) + ")"),
        report::field("DateWritten", report::stamp(header.written) + packed(164)),
        report::field("DateArrived", report::stamp(header.arrived) + packed(168)),
        report::field("UTC-Offset", std::to_string(header.utcOffsetMinutes)),
    };
    out.blocks.push_back(std::move(message));

    domain::MessageInfoBlock base;
    base.title = "Message Base Record:";
    base.fields = {
        report::field("TotalMsgs", std::to_string(base_.messageCount)),
        report::field("HighestMsg", std::to_string(base_.highMessage)),
        report::field("NextMsgno", std::to_string(base_.nextUid)),
        report::field("HighWaterMark", std::to_string(base_.highWater)),
        report::field("FirstFrame", report::hexAndDecimal(base_.firstFrame)),
        report::field("LastFrame", report::hexAndDecimal(base_.lastFrame)),
        report::field("FirstFreeFrame", report::hexAndDecimal(base_.firstFree)),
        report::field("LastFreeFrame", report::hexAndDecimal(base_.lastFree)),
        report::field("EndFrame", report::hexAndDecimal(base_.endFrame)),
        report::field("Max/Skip/Days", std::to_string(base_.maxMessages) + "  " +
                                           std::to_string(base_.skipMessages) + "  " +
                                           std::to_string(base_.keepDays)),
        // Not one of GoldED+'s: the format takes the frame header's length from
        // this field rather than from a constant, and a base stating anything
        // but 28 is one AmberEdit refuses to open at all.
        report::field("FrameHdrSize", std::to_string(frameHeaderSize_)),
    };
    out.blocks.push_back(std::move(base));

    domain::MessageInfoBlock record;
    record.title = "Message Index Record:";
    record.fields = {
        report::field("FrameOffset", report::hexAndDecimal(entry.offset)),
        report::field("MessageNumber", report::hexAndDecimal(entry.uid)),
        report::field("HashValue", report::hexAndDecimal(entry.hash)),
    };
    out.blocks.push_back(std::move(record));

    // What the frame type is called, for the two a reader can meet: a frame
    // being written over and a frame that holds no message read differently,
    // and the number alone says neither.
    std::string type = std::to_string(frame.type);
    if (frame.type == kFrameNormal) type += " (message)";
    if (frame.type == kFrameFree) type += " (free)";
    if (frame.type == kFrameUpdate) type += " (being updated)";

    // Read back off the file rather than printed from the constant. It can only
    // be the constant — readFrame() refuses a frame that says anything else —
    // but a report that prints what it expects rather than what is there is a
    // report that cannot show the one thing it would be opened for.
    std::array<unsigned char, 4> frameId{};
    (void)data_.readAt(entry.offset, frameId.data(), frameId.size()).ok();

    domain::MessageInfoBlock frameBlock;
    frameBlock.title = "Message Frame Record:";
    frameBlock.fields = {
        report::field("Frame-ID", report::hex(readU32(frameId.data()))),
        report::field("ThisFrame", report::hexAndDecimal(entry.offset)),
        report::field("PrevFrame", report::hexAndDecimal(frame.prev)),
        report::field("NextFrame", report::hexAndDecimal(frame.next)),
        report::field("FrameLength", std::to_string(frame.frameLength)),
        report::field("TotalLength", std::to_string(frame.messageLength)),
        report::field("CtrlLength", std::to_string(frame.controlLength)),
        report::field("FrameType", type),
    };
    out.blocks.push_back(std::move(frameBlock));

    domain::MessageInfoBlock stored;
    stored.title = report::dumpTitle("Message header (XMSG)", kMessageHeaderSize,
                                     kMessageHeaderSize);
    stored.bytes.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    out.blocks.push_back(std::move(stored));

    if (controlLength != 0) {
        domain::MessageInfoBlock control;
        control.bytes = report::readDump(data_, controlAt, controlLength);
        control.title =
            report::dumpTitle("Control block", controlLength, control.bytes.size());
        out.blocks.push_back(std::move(control));
    }
    if (textLength != 0) {
        domain::MessageInfoBlock text;
        text.bytes = report::readDump(data_, controlAt + controlLength, textLength);
        text.title = report::dumpTitle("Message text", textLength, text.bytes.size());
        out.blocks.push_back(std::move(text));
    }
    return out;
}

uint32_t SquishBase::uidOf(uint32_t index) const {
    if (index == 0 || index > count()) return 0;
    const uint32_t uid = index_[index - 1].uid;
    // An invalid record says so with all bits set as well as with zero.
    return uid == 0xffffffffu ? 0 : uid;
}

uint32_t SquishBase::indexOfUid(uint32_t uid, bool exact) const {
    if (uid == 0 || index_.empty()) return 0;

    // The index is sorted by UMSGID — the format requires it — so the position
    // is a binary search. The number of records before the first one past `uid`
    // is at once the 1-based position of an exact match and, where there is
    // none, of the nearest earlier message: a mark left on a message that has
    // since been packed away still says how far the reading got.
    const auto past = std::upper_bound(
        index_.begin(), index_.end(), uid,
        [](uint32_t value, const IndexEntry& entry) { return value < entry.uid; });
    const auto position = static_cast<uint32_t>(std::distance(index_.begin(), past));
    if (position == 0) return 0;
    if (exact && index_[position - 1].uid != uid) return 0;
    return position;
}

void SquishBase::forgetFreeChain() {
    freeAt_.clear();
    freeBySize_.clear();
    freeNext_ = 0;
    freeScanned_ = 0;
    freeStarted_ = false;
    freeComplete_ = false;
}

tl::expected<void, ErrorPtr> SquishBase::scanFreeChain(uint32_t length) {
    if (!freeStarted_) {
        freeNext_ = base_.firstFree;
        freeScanned_ = 0;
        freeStarted_ = true;
    }

    while (freeNext_ != 0) {
        const uint32_t at = freeNext_;
        Frame frame;
        auto done = readFrame(at, frame);
        if (!done) return tl::make_unexpected(std::move(done).error());
        if (frame.type != kFrameFree || frame.prev != freeScanned_ ||
            frame.next == at || freeAt_.count(at) != 0) {
            forgetFreeChain();
            return failure("the free chain of " + data_.path() + " is broken at " +
                           std::to_string(at));
        }

        freeAt_.emplace(at, FreeFrame{frame.prev, frame.next, frame.frameLength});
        freeBySize_.emplace(frame.frameLength, at);
        freeScanned_ = at;
        freeNext_ = frame.next;

        // Far enough: this one would hold the message, and what lies beyond it
        // is for the message that needs it.
        if (frame.frameLength >= length) return {};
    }

    // The end of it, which is worth knowing: nothing after this asks the disk
    // about the chain again.
    if (base_.firstFree != 0 && freeScanned_ != base_.lastFree) {
        forgetFreeChain();
        return failure("the free chain of " + data_.path() +
                       " does not end where its header says");
    }
    freeComplete_ = true;
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::allocateFrame(uint32_t length, uint32_t* offset,
                                                       uint32_t* frameLength) {
    *offset = 0;
    *frameLength = 0;

    // The free chain first: a deleted message leaves a hole, and reusing one is
    // what keeps a base that is written and packed for years from growing
    // without end. What has been read of it already is asked first — those are
    // the frames earlier messages passed over — and the disk only where that
    // holds nothing big enough.
    auto pick = freeBySize_.lower_bound(length);
    if (pick == freeBySize_.end() && !freeComplete_) {
        auto done = scanFreeChain(length);
        if (!done) return tl::make_unexpected(std::move(done).error());
        pick = freeBySize_.lower_bound(length);
    }

    if (pick != freeBySize_.end()) {
        const uint32_t at = pick->second;
        const auto here = freeAt_.find(at);
        // The two views must agree. They always do — they are built together
        // and changed together — and this is checked before a byte is written
        // rather than trusted: what is held here is a copy of something on the
        // disk, and a copy that has come adrift must not be what an unlink is
        // written from. Falling through costs a frame at the end of the file and
        // nothing else.
        if (here == freeAt_.end()) {
            forgetFreeChain();
        } else {
            const FreeFrame frame = here->second;

            // Out of the chain on the disk, and out of both views of it here.
            // Only the two frames either side are written, whatever the chain's
            // length.
            //
            // **The frame after this one may not have been read yet** — the walk
            // stops as soon as it has found what it was looking for — and then
            // there is nothing here to bring up to date: it will be read with
            // the links it has on the disk, which is what has just been written.
            // The one before it is always read, the walk having passed it.
            if (frame.prev != 0) {
                auto done = setFrameNext(frame.prev, frame.next);
                if (!done) return tl::make_unexpected(std::move(done).error());
                if (auto it = freeAt_.find(frame.prev); it != freeAt_.end()) {
                    it->second.next = frame.next;
                }
            }
            if (frame.next != 0) {
                auto done = setFramePrev(frame.next, frame.prev);
                if (!done) return tl::make_unexpected(std::move(done).error());
                if (auto it = freeAt_.find(frame.next); it != freeAt_.end()) {
                    it->second.prev = frame.prev;
                }
            }
            if (base_.firstFree == at) base_.firstFree = frame.next;
            if (base_.lastFree == at) base_.lastFree = frame.prev;
            // The walk is to carry on where it left off, and this was where: the
            // frame it would check the next one against is gone, so the one
            // before it stands in its place.
            if (at == freeScanned_) freeScanned_ = frame.prev;

            freeBySize_.erase(pick);
            freeAt_.erase(here);

            *offset = at;
            *frameLength = frame.frameLength;
            return {};
        }
    }

    // Nothing to reuse: the frame goes at the end of the file, and the header's
    // idea of where the end is moves with it.
    *offset = base_.endFrame;
    base_.endFrame = base_.endFrame + frameHeaderSize_ + length;
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::releaseFrame(uint32_t offset, Frame frame) {
    const uint32_t wasLastFree = base_.lastFree;

    frame.type = kFrameFree;
    frame.messageLength = 0;
    frame.controlLength = 0;
    frame.next = 0;
    frame.prev = base_.lastFree;
    // The frame keeps the length it owns: that is what the next message being
    // written measures itself against.

    if (base_.lastFree == 0) {
        auto done = writeFrame(offset, frame);
        if (!done) return tl::make_unexpected(std::move(done).error());
        base_.firstFree = offset;
        base_.lastFree = offset;
        rememberFreed(offset, wasLastFree, frame.frameLength);
        return {};
    }
    auto done2 = setFrameNext(base_.lastFree, offset);
    if (!done2) return tl::make_unexpected(std::move(done2).error());
    auto done3 = writeFrame(offset, frame);
    if (!done3) return tl::make_unexpected(std::move(done3).error());
    base_.lastFree = offset;
    rememberFreed(offset, wasLastFree, frame.frameLength);
    return {};
}

void SquishBase::rememberFreed(uint32_t offset, uint32_t after, uint32_t frameLength) {
    if (!freeStarted_) return;  // nothing is being held; the disk is the answer
    if (!freeComplete_) {
        // The frame goes on the end of a chain this has not walked to the end
        // of, so the walk would meet it again and hold it twice. There is
        // nothing to gain by keeping a part-read chain across a delete — the
        // next allocation reads what it needs — so it goes.
        forgetFreeChain();
        return;
    }

    // The frame goes on the end of the chain, which is where `releaseFrame()`
    // has just put it on the disk. A chain this cannot be kept in step with is
    // one to forget rather than one to half remember: the next allocation reads
    // it back off the disk and is right again.
    if (after != 0) {
        const auto tail = freeAt_.find(after);
        if (tail == freeAt_.end()) {
            forgetFreeChain();
            return;
        }
        tail->second.next = offset;
    }
    freeAt_.emplace(offset, FreeFrame{after, 0, frameLength});
    freeBySize_.emplace(frameLength, offset);
}

std::string SquishBase::messageBytes(const RawHeader& header, uint32_t uid,
                                     const std::string& control,
                                     const std::string& text) const {
    const uint32_t controlLength = controlBlockLength(control);
    // Zeroed, which is what the NUL closing the control block wants: the block
    // is written into the room it owns and the last byte of that room is left
    // as it was made.
    std::string bytes(kMessageHeaderSize + controlLength + text.size(), '\0');
    auto* raw = reinterpret_cast<unsigned char*>(&bytes[0]);
    encodeMessageHeader(raw, header, uid);
    if (!control.empty()) {
        std::memcpy(raw + kMessageHeaderSize, control.data(), control.size());
    }
    if (!text.empty()) {
        std::memcpy(raw + kMessageHeaderSize + controlLength, text.data(), text.size());
    }
    return bytes;
}

tl::expected<void, ErrorPtr> SquishBase::writeMessageAt(uint32_t offset,
                                                        const RawHeader& header,
                                                        uint32_t uid,
                                                        const std::string& control,
                                                        const std::string& text) {
    const std::string bytes = messageBytes(header, uid, control, text);
    if (const auto io =
            data_.writeAt(offset + frameHeaderSize_, bytes.data(), bytes.size());
        io.failed()) {
        return failure("cannot write the message at " + std::to_string(offset) + ": " +
                       io.message());
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::writeFrameWithMessage(
    uint32_t offset, const Frame& frame, const RawHeader& header, uint32_t uid,
    const std::string& control, const std::string& text) {
    if (offset < kBaseHeaderSize) {
        return failure("refusing to write a frame over the area header");
    }
    const std::string message = messageBytes(header, uid, control, text);

    // The frame header is `frameHeaderSize_` of room and `kFrameHeaderSize` of
    // fields: a base that keeps more for one has the rest left at zero, exactly
    // as writing the two separately left it.
    std::string bytes(frameHeaderSize_ + message.size(), '\0');
    encodeFrame(reinterpret_cast<unsigned char*>(&bytes[0]), frame);
    std::memcpy(&bytes[frameHeaderSize_], message.data(), message.size());

    if (const auto io = data_.writeAt(offset, bytes.data(), bytes.size()); io.failed()) {
        return failure("cannot write the message at " + std::to_string(offset) + ": " +
                       io.message());
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::writeIndexEntry(uint32_t index) {
    std::array<unsigned char, kIndexRecordSize> raw{};
    const IndexEntry& entry = index_[index - 1];
    writeU32(raw.data(), entry.offset);
    writeU32(raw.data() + 4, entry.uid);
    writeU32(raw.data() + 8, entry.hash);
    const uint64_t at = static_cast<uint64_t>(index - 1) * kIndexRecordSize;
    if (const auto io = index_file_.writeAt(at, raw.data(), raw.size()); io.failed()) {
        return failure("cannot write record " + std::to_string(index) + " of " +
                       index_file_.path() + ": " + io.message());
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::appendOne(const RawDraft& draft,
                                                   uint32_t* uid) {
    const std::string control = kludgesToControlBlock(draft.kludges);
    const uint32_t controlLength = controlBlockLength(control);
    const auto total = static_cast<uint32_t>(kMessageHeaderSize) + controlLength +
                       static_cast<uint32_t>(draft.text.size());

    uint32_t offset = 0;
    uint32_t frameLength = 0;
    auto done2 = allocateFrame(total, &offset, &frameLength);
    if (!done2) return tl::make_unexpected(std::move(done2).error());

    Frame frame;
    frame.prev = base_.lastFrame;
    frame.next = 0;
    frame.frameLength = frameLength != 0 ? frameLength : total;
    frame.messageLength = total;
    frame.controlLength = controlLength;
    frame.type = kFrameNormal;

    // The message goes at the end of the chain, which is where its number comes
    // from: Squish numbers by position and the new message is the last one.
    if (base_.lastFrame != 0) {
        auto done3 = setFrameNext(base_.lastFrame, offset);
        if (!done3) return tl::make_unexpected(std::move(done3).error());
    }
    // The frame and the message in one write: they lie next to each other and a
    // new frame has nothing in it to preserve.
    *uid = base_.nextUid;
    auto done4 =
        writeFrameWithMessage(offset, frame, draft.header, *uid, control, draft.text);
    if (!done4) return tl::make_unexpected(std::move(done4).error());

    // The index record is not written here: `settleAfterWriting()` puts the
    // whole tail down in one write once the set is in, so that a run of ten
    // thousand is one write to the .sqi and not ten thousand of twelve bytes.
    IndexEntry entry;
    entry.offset = offset;
    entry.uid = *uid;
    entry.hash = squishHash(draft.header.to) |
                 ((draft.header.attributes & kAttrRead) != 0 ? kHashRead : 0);
    index_.push_back(entry);

    base_.nextUid = *uid + 1;
    base_.messageCount = count();
    base_.highMessage = base_.messageCount;
    if (base_.firstFrame == 0) base_.firstFrame = offset;
    base_.lastFrame = offset;
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::settleAfterWriting(uint32_t from) {
    // Every record the set added, in one write, and the file cut to the message
    // count after them: Squish leaves the index long and cuts it back, and doing
    // the same keeps a base another tool wrote from carrying stale records past
    // its end.
    if (auto done = writeIndexTail(from); !done) return done;

    // Last of all, and deliberately: until the header says how many messages
    // there are, a reader coming in on the base sees the ones just written as
    // the spare index records they were a moment ago and reads the area as it
    // was. One header write for the whole set, so an area grows by all of them
    // at once or by none.
    return writeBaseHeader();
}

WriteReport SquishBase::writeAll(const std::vector<RawDraft>& drafts) {
    WriteReport report;
    if (drafts.empty()) return report;
    if (!data_.isOpen()) {
        report.failed = failure<MsgBaseError>(MsgBaseError::Kind::NoAreaOpen,
                                              std::string())
                            .value();
        return report;
    }
    if (!data_.writable() || !index_file_.writable()) {
        report.failed = failure("the base at " + data_.path() + " is not ours to write")
                            .value();
        return report;
    }

    // Both files, before anything is read that the writes depend on: the
    // message count, the next UMSGID and the free chain all come off the disk
    // under the lock and are put back under it. Once, for the whole set — this
    // reading is what the call exists to pay for once.
    FileLock lock;
    if (const auto locked = lock.acquire({&data_, &index_file_}); !locked) {
        report.failed = failure<MsgBaseError>(MsgBaseError::Kind::BaseBusy,
                                              locked.error()->message())
                            .value();
        return report;
    }
    if (auto done = reload(); !done) {
        report.failed = std::move(done).error();
        return report;
    }

    // Where the set begins, so that the index records it adds are the ones
    // written below — and only those: everything before is where it was.
    const uint32_t from = count() + 1;

    // The whole free chain, where there is a set to place in it. One message
    // reads as little of it as it can — see `scanFreeChain()` — but a set is
    // going to meet every hole anyway, and meeting them all at once is what
    // lets each message have the hole that suits it rather than the first that
    // will do. On the area this was measured in, that is the difference between
    // a file that grew by half a megabyte and one that grew by twelve.
    if (drafts.size() > 1) {
        if (auto done = scanFreeChain(kWholeChain); !done) {
            report.failed = std::move(done).error();
            return report;
        }
    }

    for (const RawDraft& draft : drafts) {
        uint32_t uid = 0;
        auto done = appendOne(draft, &uid);
        if (!done) {
            report.failed = std::move(done).error();
            break;
        }
        ++report.written;
    }

    // What went in is settled whether or not the rest followed it: the messages
    // are in the frames and in the index, and a header still saying there are
    // fewer would be a base that disagreed with itself.
    if (report.written != 0) {
        if (auto done = settleAfterWriting(from); !done) {
            report.written = 0;  // nothing is visible; nothing may be deleted
            report.failed = std::move(done).error();
        }
    }
    return report;
}

tl::expected<void, ErrorPtr> SquishBase::replace(uint32_t index, const RawDraft& draft) {
    if (!data_.isOpen()) {
        return failure<MsgBaseError>(MsgBaseError::Kind::NoAreaOpen, std::string());
    }
    if (!data_.writable() || !index_file_.writable()) {
        return failure("the base at " + data_.path() + " is not ours to write");
    }

    FileLock lock;
    if (const auto locked = lock.acquire({&data_, &index_file_}); !locked) {
        return failure<MsgBaseError>(MsgBaseError::Kind::BaseBusy,
                                     locked.error()->message());
    }
    auto done = reload();
    if (!done) return tl::make_unexpected(std::move(done).error());

    if (index == 0 || index > count()) {
        return failure("message " + std::to_string(index) + " is not there to change");
    }
    const IndexEntry entry = index_[index - 1];
    Frame frame;
    if (entry.offset == 0 || !readFrame(entry.offset, frame)) {
        return failure("message " + std::to_string(index) + " has no frame to change");
    }
    if (frame.type != kFrameNormal || frame.messageLength < kMessageHeaderSize) {
        return failure("the frame of message " + std::to_string(index) +
                       " holds no message");
    }

    // What the message keeps whatever is done to its words: when it arrived
    // here, which no amount of rewriting changes, its place in the thread, and
    // whether it has been read — a mark this system made on the message, which
    // rewriting the message does not unmake. Read back off the frame rather
    // than taken from the draft, which knows nothing of any of them. The stamp
    // it is dated by is the draft's: a message written again is written now.
    std::array<unsigned char, kMessageHeaderSize> stored{};
    if (const auto io =
            data_.readAt(entry.offset + frameHeaderSize_, stored.data(), stored.size());
        io.failed()) {
        return failure("cannot read the header of message " + std::to_string(index) +
                       ": " + io.message());
    }
    RawHeader was;
    decodeMessageHeader(stored.data(), was);

    RawHeader header = draft.header;
    header.arrived = was.arrived;
    header.replyTo = was.replyTo;
    header.replies = was.replies;
    header.seen = was.seen;

    const std::string control = kludgesToControlBlock(draft.kludges);
    const uint32_t controlLength = controlBlockLength(control);
    const auto total = static_cast<uint32_t>(kMessageHeaderSize) + controlLength +
                       static_cast<uint32_t>(draft.text.size());

    // Where it fits, it stays: a message that has grown by a line should not
    // cost the base a frame, and one that has shrunk leaves the slack in the
    // frame it already owns for the next change to grow back into.
    const bool moves = frame.frameLength < total;
    uint32_t offset = entry.offset;
    Frame target = frame;
    if (moves) {
        uint32_t frameLength = 0;
        auto done2 = allocateFrame(total, &offset, &frameLength);
        if (!done2) return tl::make_unexpected(std::move(done2).error());
        target.frameLength = frameLength != 0 ? frameLength : total;
    } else {
        // The frame says so while it is half written. It is the one thing the
        // format has to say about a message being changed, and read() already
        // answers a reader that meets it with "another task is updating this"
        // rather than with half a message.
        frame.type = kFrameUpdate;
        auto done3 = writeFrame(offset, frame);
        if (!done3) return tl::make_unexpected(std::move(done3).error());
    }
    target.messageLength = total;
    target.controlLength = controlLength;
    target.type = kFrameNormal;

    auto done4 = writeMessageAt(offset, header, entry.uid, control, draft.text);
    if (!done4) return tl::make_unexpected(std::move(done4).error());
    auto done5 = writeFrame(offset, target);
    if (!done5) return tl::make_unexpected(std::move(done5).error());

    // The index record names where the message is and hashes the name it is
    // addressed to; both can have changed with it. The UMSGID cannot: it is
    // what says this is still the same message.
    index_[index - 1].offset = offset;
    index_[index - 1].hash = squishHash(draft.header.to) |
                             ((draft.header.attributes & kAttrRead) != 0 ? kHashRead : 0);
    auto done6 = writeIndexEntry(index);
    if (!done6) return tl::make_unexpected(std::move(done6).error());
    if (!moves) return {};

    // It moved: the messages either side of it are linked to where it went, and
    // the frame it left goes on the free chain for the next message to grow
    // into. In that order, and after the index record — a reader arriving
    // between the steps finds the message at its new frame and the old one
    // still holding what it held, never an index pointing into free space.
    if (frame.prev != 0) {
        auto done7 = setFrameNext(frame.prev, offset);
        if (!done7) return tl::make_unexpected(std::move(done7).error());
    }
    if (frame.next != 0) {
        auto done8 = setFramePrev(frame.next, offset);
        if (!done8) return tl::make_unexpected(std::move(done8).error());
    }
    if (base_.firstFrame == entry.offset) base_.firstFrame = offset;
    if (base_.lastFrame == entry.offset) base_.lastFrame = offset;
    auto done9 = releaseFrame(entry.offset, frame);
    if (!done9) return tl::make_unexpected(std::move(done9).error());

    return writeBaseHeader();
}

tl::expected<void, ErrorPtr> SquishBase::writeIndexTail(uint32_t from) {
    std::vector<unsigned char> tail(static_cast<size_t>(count() - from + 1) *
                                    kIndexRecordSize);
    for (uint32_t at = from; at <= count(); ++at) {
        unsigned char* raw =
            tail.data() + (static_cast<size_t>(at - from) * kIndexRecordSize);
        writeU32(raw, index_[at - 1].offset);
        writeU32(raw + 4, index_[at - 1].uid);
        writeU32(raw + 8, index_[at - 1].hash);
    }
    if (!tail.empty() && index_file_
                             .writeAt(static_cast<uint64_t>(from - 1) * kIndexRecordSize,
                                      tail.data(), tail.size())
                             .failed()) {
        return failure("cannot rewrite the tail of " + index_file_.path());
    }
    if (!index_file_.truncate(static_cast<uint64_t>(count()) * kIndexRecordSize)) {
        return failure("cannot shorten " + index_file_.path());
    }
    return {};
}

tl::expected<void, ErrorPtr> SquishBase::removeAll(const std::vector<uint32_t>& indexes) {
    if (!data_.isOpen()) {
        return failure<MsgBaseError>(MsgBaseError::Kind::NoAreaOpen, std::string());
    }
    if (indexes.empty()) return {};
    if (!data_.writable() || !index_file_.writable()) {
        return failure("the base at " + data_.path() + " is not ours to write");
    }

    FileLock lock;
    if (const auto locked = lock.acquire({&data_, &index_file_}); !locked) {
        return failure<MsgBaseError>(MsgBaseError::Kind::BaseBusy,
                                     locked.error()->message());
    }
    auto done = reload();
    if (!done) return tl::make_unexpected(std::move(done).error());

    auto targets = sortedTargets(indexes, count());
    if (!targets) return tl::make_unexpected(std::move(targets).error());

    // Every frame read before any of them is written: what a message is linked
    // to is read off the frame it is in, and a frame that will not read is a
    // set that cannot be taken out as one. Nothing has been written at this
    // point, so refusing here leaves the base as it was.
    std::vector<Frame> frames(targets->size());
    std::vector<uint32_t> offsets(targets->size());
    for (size_t i = 0; i < targets->size(); ++i) {
        const uint32_t index = (*targets)[i];
        const IndexEntry& entry = index_[index - 1];
        if (entry.offset == 0 || !readFrame(entry.offset, frames[i])) {
            return failure("message " + std::to_string(index) + " has no frame to free");
        }
        offsets[i] = entry.offset;
    }

    // The index as it will stand, built in one pass rather than by taking a
    // record out of the middle of it for each message.
    std::vector<IndexEntry> kept;
    kept.reserve(index_.size() - targets->size());
    auto target = targets->begin();
    for (uint32_t index = 1; index <= count(); ++index) {
        if (target != targets->end() && *target == index) {
            ++target;
            continue;
        }
        kept.push_back(index_[index - 1]);
    }

    // The index first and the frames after it, which is the order one delete
    // takes them in as well: a reader arriving between the two finds an index
    // that is one message shorter and every record in it pointing at a frame
    // that is still a message, never a record pointing into free space.
    const uint32_t from = targets->front();
    index_ = std::move(kept);
    auto written = writeIndexTail(from);
    if (!written) return tl::make_unexpected(std::move(written).error());

    // Which frames are going, by offset, so that a neighbour that is itself one
    // of the set can be told from one that stays. Sorted and searched rather
    // than hashed: a chunk is thousands of frames, and this is walked once.
    std::vector<uint32_t> going = offsets;
    std::sort(going.begin(), going.end());

    // The chain, a run of frames at a time. The set is in message order and so
    // is the chain, so a run of the set is a run of the chain and is linked over
    // as one: what stands before the first of the run is linked to what stands
    // after the last, and the frames between them are nobody's neighbour any
    // more. The run is followed through the frames themselves and not through
    // the numbers — an index that has drifted from the chain it indexes is a
    // base to leave linked correctly, not one to write a guess into.
    for (size_t i = 0; i < targets->size();) {
        size_t last = i;
        while (last + 1 < targets->size() && frames[last].next == offsets[last + 1]) {
            ++last;
        }
        // And where it has drifted, the neighbour either side is walked to
        // rather than assumed: a frame that is itself going is passed over, or
        // the chain would be left pointing into the free space below.
        uint32_t before = frames[i].prev;
        while (before != 0 && std::binary_search(going.begin(), going.end(), before)) {
            Frame skipped;
            if (!readFrame(before, skipped)) break;
            before = skipped.prev;
        }
        uint32_t after = frames[last].next;
        while (after != 0 && std::binary_search(going.begin(), going.end(), after)) {
            Frame skipped;
            if (!readFrame(after, skipped)) break;
            after = skipped.next;
        }
        if (before != 0) {
            auto linked = setFrameNext(before, after);
            if (!linked) return tl::make_unexpected(std::move(linked).error());
        }
        if (after != 0) {
            auto linked = setFramePrev(after, before);
            if (!linked) return tl::make_unexpected(std::move(linked).error());
        }
        i = last + 1;
    }
    base_.firstFrame = index_.empty() ? 0 : index_.front().offset;
    base_.lastFrame = index_.empty() ? 0 : index_.back().offset;

    // And the frames themselves, each onto the end of the free chain for the
    // next message written to grow into.
    for (size_t i = 0; i < offsets.size(); ++i) {
        auto freed = releaseFrame(offsets[i], frames[i]);
        if (!freed) return tl::make_unexpected(std::move(freed).error());
    }

    base_.messageCount = count();
    base_.highMessage = base_.messageCount;
    // The high-water mark is a message number, so every message taken out from
    // under it moves it down by one.
    const auto under = static_cast<uint32_t>(std::distance(
        targets->begin(),
        std::upper_bound(targets->begin(), targets->end(), base_.highWater)));
    base_.highWater -= std::min(base_.highWater, under);

    return writeBaseHeader();
}

tl::expected<void, ErrorPtr> SquishBase::markSeen(uint32_t index) {
    return setAttributes(index, kAttrSeen, /*mirrorInIndex=*/false);
}

tl::expected<void, ErrorPtr> SquishBase::markReceived(uint32_t index) {
    return setAttributes(index, kAttrRead, /*mirrorInIndex=*/true);
}

tl::expected<void, ErrorPtr> SquishBase::setAttributes(uint32_t index, uint32_t bits,
                                                       bool mirrorInIndex) {
    if (!data_.isOpen()) {
        return failure<MsgBaseError>(MsgBaseError::Kind::NoAreaOpen, std::string());
    }
    if (!data_.writable()) {
        return failure("the base at " + data_.path() + " is not ours to write");
    }

    FileLock lock;
    if (const auto locked = lock.acquire({&data_, &index_file_}); !locked) {
        return failure<MsgBaseError>(MsgBaseError::Kind::BaseBusy,
                                     locked.error()->message());
    }
    auto done = reload();
    if (!done) return tl::make_unexpected(std::move(done).error());

    if (index == 0 || index > count()) {
        return failure("message " + std::to_string(index) + " is not there to mark");
    }
    const IndexEntry entry = index_[index - 1];
    Frame frame;
    if (entry.offset == 0 || !readFrame(entry.offset, frame)) {
        return failure("message " + std::to_string(index) + " has no frame to mark");
    }
    if (frame.type != kFrameNormal || frame.messageLength < kMessageHeaderSize) {
        return failure("the frame of message " + std::to_string(index) +
                       " holds no message");
    }

    const uint64_t at = entry.offset + frameHeaderSize_;
    std::array<unsigned char, 4> raw{};
    if (const auto io = data_.readAt(at, raw.data(), raw.size()); io.failed()) {
        return failure("cannot read the attributes of message " + std::to_string(index) +
                       ": " + io.message());
    }
    const uint32_t attributes = readU32(raw.data());
    if ((attributes & bits) == bits) return {};

    writeU32(raw.data(), attributes | bits);
    if (const auto io = data_.writeAt(at, raw.data(), raw.size()); io.failed()) {
        return failure("cannot mark message " + std::to_string(index) + ": " +
                       io.message());
    }

    // The index's own copy of the answer, where there is one: a record whose
    // hash said the message was unread beside a frame that says it has been
    // read is a base the husky tools would put back the other way round.
    if (mirrorInIndex && (index_[index - 1].hash & kHashRead) == 0) {
        index_[index - 1].hash |= kHashRead;
        auto written = writeIndexEntry(index);
        if (!written) return tl::make_unexpected(std::move(written).error());
    }
    return {};
}

}  // namespace amberedit::msgbase
