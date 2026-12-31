// Turns a SOFA file into one of the head filter assets in resources/hrtf, exactly as an import in the
// app would: bakeears <in.sofa> <out.hrtf>
#include "engine/audio/spatial/HrtfConvert.h"
#include "engine/audio/spatial/SofaFile.h"

#include <QFile>

#include <cstdio>

int main(int argc, char **argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: bakeears <in.sofa> <out.hrtf>\n");
        return 2;
    }
    QFile in(QString::fromLocal8Bit(argv[1]));
    if (!in.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    const auto measurement = drift::readSofa(in.readAll());
    if (!measurement) {
        std::fprintf(stderr, "%s\n", qUtf8Printable(measurement.error()));
        return 1;
    }
    const auto data = drift::convertHrirs(*measurement);
    if (!data) {
        std::fprintf(stderr, "cannot convert it (problem %d)\n", int(data.error()));
        return 1;
    }
    const std::vector<std::byte> asset = drift::HrtfSet::write(*data);
    QFile out(QString::fromLocal8Bit(argv[2]));
    if (!out.open(QIODevice::WriteOnly)
        || out.write(reinterpret_cast<const char *>(asset.data()), qint64(asset.size())) != qint64(asset.size())) {
        std::fprintf(stderr, "cannot write %s\n", argv[2]);
        return 1;
    }
    std::printf("%zu of %zu directions, %zu bytes\n", data->directions.size(), measurement->positions.size(), asset.size());
    return 0;
}
