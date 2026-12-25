#include "Mp4TrackNames.h"

#include <QFile>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace {

struct Box
{
    QByteArray type;
    QByteArray payload;
};

// The child boxes of a box's payload. A malformed size ends the list.
QList<Box> children(const QByteArray &data)
{
    QList<Box> boxes;
    qsizetype at = 0;
    while (at + 8 <= data.size()) {
        quint64 size = qFromBigEndian<quint32>(data.constData() + at);
        qsizetype header = 8;
        if (size == 1) {
            if (at + 16 > data.size()) break;
            size = qFromBigEndian<quint64>(data.constData() + at + 8);
            header = 16;
        } else if (size == 0) {
            size = quint64(data.size() - at);
        }
        if (size < quint64(header) || size > quint64(data.size() - at)) break;
        boxes.append({data.mid(at + 4, 4), data.mid(at + header, qsizetype(size) - header)});
        at += qsizetype(size);
    }
    return boxes;
}

QByteArray child(const QByteArray &data, const char *type)
{
    for (const Box &box : children(data))
        if (box.type == type) return box.payload;
    return {};
}

QByteArray box(const QByteArray &type, const QByteArray &payload)
{
    QByteArray out(4, '\0');
    qToBigEndian(quint32(payload.size() + 8), out.data());
    return out + type + payload;
}

template <typename T> T number(const QByteArray &data, qsizetype at)
{
    return at + qsizetype(sizeof(T)) <= data.size() ? qFromBigEndian<T>(data.constData() + at) : T(0);
}

template <typename T> void put(QByteArray &data, qsizetype at, T value)
{
    if (at + qsizetype(sizeof(T)) <= data.size()) qToBigEndian(value, data.data() + at);
}

// mvhd and mdhd: version and flags, two times (4 or 8 bytes each), the time scale, the duration.
quint32 timeScale(const QByteArray &header) { return number<quint32>(header, header.startsWith('\1') ? 20 : 12); }

// The box again with another duration. at0, at1: where it is in version 0 (32 bit) and version 1 (64 bit).
QByteArray withDuration(QByteArray header, qint64 duration, qsizetype at0, qsizetype at1)
{
    if (header.startsWith('\1')) put<quint64>(header, at1, quint64(duration));
    else put<quint32>(header, at0, quint32(std::min<qint64>(duration, 0xFFFFFFFF)));
    return header;
}

// The track with an edit list that plays only the shown ranges. The list it has says how its media lies on the file's
// clock: an empty stretch first, maybe, then the media from some time on (AAC's priming, the delay of B-frames).
QByteArray withEdits(const QByteArray &trak, quint32 movieScale, const QList<QPair<double, double>> &shown)
{
    const quint32 scale = timeScale(child(child(trak, "mdia"), "mdhd"));
    if (!scale || !movieScale) return trak;
    const QByteArray old = child(child(trak, "edts"), "elst");
    const bool wide = old.startsWith('\1');
    double lead = 0, media = 0; // s before the media starts; where in the media it starts
    for (quint32 i = 0, n = number<quint32>(old, 4); i < n && i < 2; ++i) {
        const qsizetype at = 8 + i * (wide ? 20 : 12);
        const qint64 length = wide ? number<qint64>(old, at) : number<quint32>(old, at);
        const qint64 from = wide ? number<qint64>(old, at + 8) : number<qint32>(old, at + 4);
        if (from < 0) lead += double(length) / movieScale;
        else { media = double(from) / scale; break; }
    }
    QByteArray list;
    quint32 count = 0;
    const auto add = [&](double seconds, qint64 from) {
        QByteArray entry(20, '\0');
        put<qint64>(entry, 0, std::llround(seconds * movieScale));
        put<qint64>(entry, 8, from);
        put<quint16>(entry, 16, 1); // normal speed
        list += entry;
        ++count;
    };
    qint64 total = 0;
    for (const auto &[from, to] : shown) {
        const double late = std::clamp(lead - from, 0.0, to - from);
        if (late > 0) add(late, -1);
        if (to - from > late) add(to - from - late, std::llround((media + from + late - lead) * scale));
        total += std::llround((to - from) * movieScale);
    }
    QByteArray head(8, '\0');
    head[0] = 1;
    put<quint32>(head, 4, count);
    const QByteArray edits = box("edts", box("elst", head + list));
    QByteArray out;
    for (const Box &part : children(trak)) {
        if (part.type == "edts") continue;
        out += box(part.type, part.type == "tkhd" ? withDuration(part.payload, total, 20, 28) : part.payload);
        if (part.type == "tkhd") out += edits;
    }
    return out;
}

struct MoovAt
{
    qint64 at = -1;     // the box itself
    qint64 header = 0;
    qint64 size = 0;
};

// Walks the top-level boxes by their headers: the moov box often sits at the end, after gigabytes of media.
MoovAt findMoov(QFile &file)
{
    qint64 at = 0;
    const qint64 total = file.size();
    while (at + 8 <= total) {
        if (!file.seek(at)) return {};
        const QByteArray header = file.read(16);
        if (header.size() < 8) return {};
        quint64 size = qFromBigEndian<quint32>(header.constData());
        qint64 skip = 8;
        if (size == 1) {
            if (header.size() < 16) return {};
            size = qFromBigEndian<quint64>(header.constData() + 8);
            skip = 16;
        } else if (size == 0) {
            size = quint64(total - at);
        }
        if (size < quint64(skip) || size > quint64(total - at)) return {};
        const QByteArray type = header.mid(4, 4);
        if (at == 0 && type != "ftyp" && type != "moov" && type != "wide" && type != "free" && type != "mdat") return {}; // not MP4/MOV
        if (type == "moov") {
            if (size > 64ull * 1024 * 1024) return {}; // a real moov is a few MB at most
            return {at, skip, qint64(size)};
        }
        at += qint64(size);
    }
    return {};
}

} // namespace

Mp4TrackNames Mp4TrackNames::parseMoov(const QByteArray &moov)
{
    Mp4TrackNames names;
    for (const Box &trak : children(moov)) {
        if (trak.type != "trak") continue;
        // hdlr: version and flags (4), pre_defined (4), handler_type (4).
        const QByteArray hdlr = child(child(trak.payload, "mdia"), "hdlr");
        const QByteArray kind = hdlr.mid(8, 4);
        QByteArray name = child(child(trak.payload, "udta"), "name");
        const qsizetype end = name.indexOf('\0');
        if (end >= 0) name.truncate(end);
        const QString text = QString::fromUtf8(name).trimmed();
        if (kind == "soun") names.audio.append(text);
        else if (kind == "sbtl" || kind == "text" || kind == "subt") names.subtitles.append(text);
    }
    return names;
}

Mp4TrackNames Mp4TrackNames::read(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const MoovAt moov = findMoov(file);
    if (moov.at < 0 || !file.seek(moov.at + moov.header)) return {};
    return parseMoov(file.read(moov.size - moov.header));
}

bool Mp4TrackNames::writeAudio(const QString &path, const QStringList &audio, const QList<QPair<double, double>> &shown)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) return false;
    const MoovAt moov = findMoov(file);
    // Growing it moves nothing only when it is last: the media's offsets inside it stay right.
    if (moov.at < 0 || moov.at + moov.size != file.size() || !file.seek(moov.at + moov.header)) return false;
    QByteArray payload;
    int track = 0;
    const QByteArray old = file.read(moov.size - moov.header);
    const quint32 scale = timeScale(child(old, "mvhd"));
    double length = 0;
    for (const auto &[from, to] : shown) length += to - from;
    for (const Box &part : children(old)) {
        QByteArray inside = part.payload;
        if (part.type == "trak" && !shown.isEmpty()) inside = withEdits(inside, scale, shown);
        if (part.type == "mvhd" && !shown.isEmpty()) inside = withDuration(inside, std::llround(length * scale), 16, 24);
        if (part.type == "trak" && child(child(inside, "mdia"), "hdlr").mid(8, 4) == "soun") {
            const QString name = audio.value(track++);
            if (!name.isEmpty()) inside += box("udta", box("name", name.toUtf8()));
        }
        payload += box(part.type, inside);
    }
    const QByteArray out = box("moov", payload);
    return file.seek(moov.at) && file.write(out) == out.size() && file.resize(moov.at + out.size());
}
