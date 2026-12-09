#include "engine/ml/audio/StemSeparator.h"

#include <QtTest>

#include <cmath>
#include <vector>

// The separator derives its second stem by subtracting the first from the mixture, which is easy
// to get wrong in a way no compiler catches. The model ships as an addon, so this is skipped where
// it is not installed. The transform it runs at is covered by tst_stft.
class TestStemSeparator : public QObject
{
    Q_OBJECT

private slots:
    void separationKeepsTheMixture();
};

namespace {

std::vector<float> testTone(int samples, float rate, float hz)
{
    std::vector<float> pcm(size_t(samples), 0.0f);
    for (int i = 0; i < samples; ++i) {
        const float t = float(i) / rate;
        pcm[size_t(i)] = 0.3f * std::sin(6.2831853f * hz * t)
                         + 0.1f * std::sin(6.2831853f * hz * 4.0f * t);
    }
    return pcm;
}

} // namespace

// The two stems are not independent: the second is the mixture minus the first, scaled by the
// model's compensation. So putting them back together has to return the mixture exactly, whatever
// the model predicted.
void TestStemSeparator::separationKeepsTheMixture()
{
    if (!drift::StemSeparator::modelPresent())
        QSKIP("No stem-separation model installed");

    drift::StemSeparator &separator = drift::StemSeparator::instance();
    if (!separator.available())
        QSKIP(qPrintable(separator.lastError()));

    QCOMPARE(separator.stems().size(), 2);
    QCOMPARE(separator.stems().first(), QStringLiteral("vocals"));
    QVERIFY(separator.sampleRate() > 0);

    const int samples = separator.sampleRate() * 2;
    const std::vector<std::vector<float>> mix{
        testTone(samples, float(separator.sampleRate()), 220.0f),
        testTone(samples, float(separator.sampleRate()), 330.0f)};

    const auto stems = separator.separate(mix, {});
    QCOMPARE(stems.size(), size_t(2));
    for (const auto &stem : stems) {
        QCOMPARE(stem.size(), size_t(2));
        for (const auto &channel : stem)
            QCOMPARE(channel.size(), size_t(samples));
    }

    // Anything the model declined to call a voice has to still be in the other stem. The
    // compensation the package declares is not exposed, so it is read off the loudest predicted
    // sample and then every other sample has to agree with it.
    size_t loudestCh = 0;
    int loudest = 0;
    for (size_t ch = 0; ch < mix.size(); ++ch) {
        for (int i = 0; i < samples; ++i) {
            if (std::abs(stems[0][ch][size_t(i)]) > std::abs(stems[0][loudestCh][size_t(loudest)])) {
                loudestCh = ch;
                loudest = i;
            }
        }
    }
    const float voice = stems[0][loudestCh][size_t(loudest)];
    QVERIFY2(std::abs(voice) > 1e-6f, "the model predicted silence everywhere");
    const float compensate =
        (mix[loudestCh][size_t(loudest)] - stems[1][loudestCh][size_t(loudest)]) / voice;
    QVERIFY2(compensate > 0.9f && compensate < 1.5f,
             qPrintable(QStringLiteral("implausible compensation %1").arg(compensate)));

    float worst = 0.0f;
    for (size_t ch = 0; ch < mix.size(); ++ch) {
        for (int i = 0; i < samples; ++i) {
            const float sum = stems[1][ch][size_t(i)] + stems[0][ch][size_t(i)] * compensate;
            worst = std::max(worst, std::abs(sum - mix[ch][size_t(i)]));
        }
    }
    QVERIFY2(worst < 1e-5f, qPrintable(QStringLiteral("worst reconstruction error %1").arg(worst)));
}

QTEST_MAIN(TestStemSeparator)
#include "tst_stemseparator.moc"
