#ifndef RUNTIME_RESTRICTION_REGISTRY_RESTRICTION_RELEASE_AUTHORIZATION_HPP
#define RUNTIME_RESTRICTION_REGISTRY_RESTRICTION_RELEASE_AUTHORIZATION_HPP

#include "runtime/restriction_registry/restriction_type.hpp"
#include "runtime/restriction_registry/restriction_id.hpp"
#include <cstdint>
#include <string>

namespace runtime
{

  class RuntimeController;

  class RestrictionReleaseAuthorization {
  public:
    RestrictionReleaseAuthorization(const RestrictionReleaseAuthorization&) = delete;

    RestrictionReleaseAuthorization& operator=(const RestrictionReleaseAuthorization&) = delete;

    RestrictionReleaseAuthorization(RestrictionReleaseAuthorization&&) = delete;

    RestrictionReleaseAuthorization& operator=(RestrictionReleaseAuthorization&&) = delete;

    ~RestrictionReleaseAuthorization() = default;

    const RestrictionId& getRestrictionId() const noexcept;
    RestrictionType getRestrictionType() const noexcept;
    std::uint64_t getExpectedVersion() const noexcept;
    const std::string& getReleaseReason() const noexcept;

    bool tryConsume() noexcept;

    private:
    friend class RuntimeController;

    // Private constructor and private data members.
    RestrictionReleaseAuthorization(RestrictionId restriction_id, RestrictionType restriction_type, std::uint64_t expected_version, std::string release_reason);

    const RestrictionId restriction_id_;
    const RestrictionType restriction_type_;
    const std::uint64_t expected_version_;
    const std::string release_reason_;

    bool consumed_;
    };
}// namespace runtime

#endif
