#include "Zip.h"

#include <QVector>

namespace Zip {

namespace {

void put16(QByteArray *out, quint16 v)
{
    out->append(char(v & 0xff));
    out->append(char((v >> 8) & 0xff));
}

void put32(QByteArray *out, quint32 v)
{
    out->append(char(v & 0xff));
    out->append(char((v >> 8) & 0xff));
    out->append(char((v >> 16) & 0xff));
    out->append(char((v >> 24) & 0xff));
}

quint16 get16(const QByteArray &d, int at)
{
    return quint16(quint8(d.at(at))) | (quint16(quint8(d.at(at + 1))) << 8);
}

quint32 get32(const QByteArray &d, int at)
{
    return quint32(quint8(d.at(at))) | (quint32(quint8(d.at(at + 1))) << 8)
            | (quint32(quint8(d.at(at + 2))) << 16) | (quint32(quint8(d.at(at + 3))) << 24);
}

constexpr quint32 kLocalSig = 0x04034b50;
constexpr quint32 kCentralSig = 0x02014b50;
constexpr quint32 kEocdSig = 0x06054b50;

} // namespace

quint32 crc32(const QByteArray &data)
{
    static quint32 table[256];
    static bool built = false;
    if (!built) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        built = true;
    }
    quint32 c = 0xffffffffu;
    for (char ch : data)
        c = table[(c ^ quint8(ch)) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

QByteArray write(const QVector<QPair<QString, QByteArray>> &entries)
{
    QByteArray out;
    struct Record
    {
        QByteArray name;
        quint32 crc;
        quint32 size;
        quint32 offset;
    };
    QVector<Record> records;

    for (const auto &e : entries) {
        const QByteArray name = e.first.toUtf8();
        const QByteArray &data = e.second;
        Record r{name, crc32(data), quint32(data.size()), quint32(out.size())};

        put32(&out, kLocalSig);
        put16(&out, 20); // version needed
        put16(&out, 0);  // flags
        put16(&out, 0);  // method: stored
        put16(&out, kEpochTime);
        put16(&out, kEpochDate);
        put32(&out, r.crc);
        put32(&out, r.size);
        put32(&out, r.size);
        put16(&out, quint16(name.size()));
        put16(&out, 0); // extra
        out.append(name);
        out.append(data);

        records.push_back(r);
    }

    const quint32 cdOffset = quint32(out.size());
    for (const Record &r : records) {
        put32(&out, kCentralSig);
        put16(&out, 20); // version made by
        put16(&out, 20); // version needed
        put16(&out, 0);
        put16(&out, 0);
        put16(&out, kEpochTime);
        put16(&out, kEpochDate);
        put32(&out, r.crc);
        put32(&out, r.size);
        put32(&out, r.size);
        put16(&out, quint16(r.name.size()));
        put16(&out, 0); // extra
        put16(&out, 0); // comment
        put16(&out, 0); // disk number
        put16(&out, 0); // internal attributes
        put32(&out, 0); // external attributes
        put32(&out, r.offset);
        out.append(r.name);
    }
    const quint32 cdSize = quint32(out.size()) - cdOffset;

    put32(&out, kEocdSig);
    put16(&out, 0);
    put16(&out, 0);
    put16(&out, quint16(records.size()));
    put16(&out, quint16(records.size()));
    put32(&out, cdSize);
    put32(&out, cdOffset);
    put16(&out, 0); // comment
    return out;
}

QMap<QString, QByteArray> read(const QByteArray &archive, QString *error)
{
    QMap<QString, QByteArray> out;
    const auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QMap<QString, QByteArray>();
    };

    // The end-of-central-directory record is last, but a comment may follow it.
    int eocd = -1;
    for (int i = archive.size() - 22; i >= 0 && i >= archive.size() - 65557; --i) {
        if (get32(archive, i) == kEocdSig) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0)
        return fail(QStringLiteral("not a ZIP archive: no end-of-central-directory record"));

    const int count = get16(archive, eocd + 10);
    int at = int(get32(archive, eocd + 16));

    for (int i = 0; i < count; ++i) {
        if (at + 46 > archive.size() || get32(archive, at) != kCentralSig)
            return fail(QStringLiteral("damaged central directory at entry %1").arg(i));
        const quint16 method = get16(archive, at + 10);
        const quint32 size = get32(archive, at + 24);
        const quint16 nameLen = get16(archive, at + 28);
        const quint16 extraLen = get16(archive, at + 30);
        const quint16 commentLen = get16(archive, at + 32);
        const quint32 offset = get32(archive, at + 42);
        const QString name = QString::fromUtf8(archive.mid(at + 46, nameLen));

        if (method != 0)
            return fail(QStringLiteral("\"%1\" is compressed; this reader only stores").arg(name));

        if (int(offset) + 30 > archive.size() || get32(archive, int(offset)) != kLocalSig)
            return fail(QStringLiteral("damaged local header for \"%1\"").arg(name));
        const quint16 localName = get16(archive, int(offset) + 26);
        const quint16 localExtra = get16(archive, int(offset) + 28);
        const int dataAt = int(offset) + 30 + localName + localExtra;
        if (dataAt + int(size) > archive.size())
            return fail(QStringLiteral("\"%1\" runs past the end of the archive").arg(name));

        out.insert(name, archive.mid(dataAt, int(size)));
        at += 46 + nameLen + extraLen + commentLen;
    }

    if (error)
        error->clear();
    return out;
}

} // namespace Zip
