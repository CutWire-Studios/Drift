#pragma once

#include <QString>

#include <expected>

// Result of an operation that can fail with a user-visible message. Replaces the old
// `bool f(..., QString *error)` style, where a caller could pass nullptr and drop the error.
// Functions returning it are marked [[nodiscard]].
template <typename T = void>
using Expected = std::expected<T, QString>;
