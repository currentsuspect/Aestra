// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief For a built-in plugin whose window changes things that are not parameters (the EQ nodes a person adds).
 *
 * Undo compares these numbers beside the parameters. Always the same length and order.
 */
class IValuesBesideParameters {
public:
    virtual ~IValuesBesideParameters() = default;
    virtual std::vector<float> valuesBesideParameters() const = 0;
    virtual void setValuesBesideParameters(const std::vector<float>& values) = 0;
};

} // namespace Audio
} // namespace Aestra
