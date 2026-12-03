#include "FuzzCommon.h"

#include "core/interchange/premiere/MogrtReader.h"

#include <QTemporaryDir>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QString path = fuzzWriteInput(data, size);
    drift::mogrt::MogrtTemplate tmpl;
    drift::interchange::InterchangeReport report;
    (void)drift::mogrt::analyzeTemplate(path, &tmpl, &report);

    QTemporaryDir dest;
    (void)drift::mogrt::readTemplate(path, dest.path());
    return 0;
}
