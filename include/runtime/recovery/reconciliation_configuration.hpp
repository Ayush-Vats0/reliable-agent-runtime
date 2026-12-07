#ifndef RUNTIME_RECONCILIATION_CONFIGURATION_HPP
#define RUNTIME_RECONCILIATION_CONFIGURATION_HPP

#include <chrono>
#include <cstdint>

namespace runtime::recovery
{

class ReconciliationConfiguration final
{
public:

    ReconciliationConfiguration(std::uint32_t maximum_queries, std::chrono::milliseconds maximum_processing_duration) noexcept
        : maximum_queries_(maximum_queries), maximum_processing_duration_(maximum_processing_duration)
    {
    }

    [[nodiscard]]
    std::uint32_t maximumQueries() const noexcept
    {
        return maximum_queries_;
    }

    [[nodiscard]]
    std::chrono::milliseconds maximumProcessingDuration() const noexcept
    {
        return maximum_processing_duration_;
    }

private:

    std::uint32_t maximum_queries_;
    std::chrono::milliseconds maximum_processing_duration_;
};

}

#endif
