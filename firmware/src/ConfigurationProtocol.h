#pragma once
#include <cstdint>

namespace ConfigurationProtocol {
constexpr uint8_t version = 2;
constexpr const char* stateSchema = "bodaqs.web.state.v2";
constexpr const char* profilesSchema = "bodaqs.config.profiles.v2";
constexpr const char* profileSchema = "bodaqs.config.profile.v2";
constexpr const char* changeSchema = "bodaqs.config.profile_change.v2";
} // namespace ConfigurationProtocol
