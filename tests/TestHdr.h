#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <functional>

// Writes a Radiance picture with the linear colour of `at(u, v)`, both from 0 to 1 and v downwards, for
// tests of environments that should not ship one. `packed` uses the run-length layout of real files.
inline bool writeHdr(const QString &path, int width, int height, const std::function<QVector3D(float, float)> &at,
                     bool packed = false, const char *magic = "#?RADIANCE")
{
    QByteArray out = QByteArray(magic) + "\nFORMAT=32-bit_rle_rgbe\n\n-Y " + QByteArray::number(height) + " +X "
                     + QByteArray::number(width) + "\n";
    for (int y = 0; y < height; ++y) {
        QByteArray row;
        for (int x = 0; x < width; ++x) {
            const QVector3D c = at((float(x) + 0.5f) / float(width), (float(y) + 0.5f) / float(height));
            int exponent = 0;
            const float most = std::max({c.x(), c.y(), c.z()});
            if (most > 1e-20f)
                std::frexp(most, &exponent);
            const float scale = std::ldexp(256.f, -exponent);
            for (int i = 0; i < 3; ++i)
                row.append(char(uchar(std::clamp(int(c[i] * scale), 0, 255))));
            row.append(char(uchar(most > 1e-20f ? exponent + 128 : 0)));
        }
        if (!packed) {
            out.append(row);
            continue;
        }
        out.append(char(2));
        out.append(char(2));
        out.append(char(width >> 8));
        out.append(char(width & 0xff));
        for (int channel = 0; channel < 4; ++channel) {
            for (int x = 0; x < width;) {
                int run = 1;
                while (x + run < width && run < 127 && row[(x + run) * 4 + channel] == row[x * 4 + channel])
                    ++run;
                out.append(char(uchar(run > 1 ? 128 + run : 1)));
                out.append(row[x * 4 + channel]);
                x += run;
            }
        }
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(out) == out.size();
}
