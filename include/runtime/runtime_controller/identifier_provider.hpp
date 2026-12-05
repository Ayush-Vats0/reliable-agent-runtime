#ifndef RUNTIME_IDENTIFIER_PROVIDER_HPP
#define RUNTIME_IDENTIFIER_PROVIDER_HPP

#include "runtime/operation/operation_id.hpp"
#include "runtime/operation/attempt_id.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"

namespace runtime
{

class IdentifierProvider
{
public:
    virtual ~IdentifierProvider() = default;

    IdentifierProvider(const IdentifierProvider&) = delete;
    IdentifierProvider& operator=(const IdentifierProvider&) = delete;

    IdentifierProvider(IdentifierProvider&&) = delete;
    IdentifierProvider& operator=(IdentifierProvider&&) = delete;

    [[nodiscard]]
    virtual OperationId nextOperationId() = 0;

    [[nodiscard]]
    virtual AttemptId nextAttemptId() = 0;

    [[nodiscard]]
    virtual RestrictionId nextRestrictionId() = 0;

protected:
    IdentifierProvider() = default;
};

} // namespace runtime

#endif // RUNTIME_IDENTIFIER_PROVIDER_HPP
