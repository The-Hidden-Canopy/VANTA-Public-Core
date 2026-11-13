#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <vector>
namespace vanta::public_core {
enum class ServiceStatus { ok, unsupported, request_too_large, response_too_large, failed };
struct ServiceResult { ServiceStatus status{ServiceStatus::unsupported}; std::vector<std::uint8_t> bytes; };
// Caller-owned, externally serialized registry. No wire format or engine authority.
class LocalServices {
public:
 using Handler = std::function<ServiceResult(std::span<const std::uint8_t>)>;
 explicit LocalServices(std::size_t limit = 65536) : limit_(limit) {}
 bool add(std::uint64_t service, std::uint32_t method, Handler handler) {
  if (!handler) return false;
  return handlers_.emplace(std::make_pair(service, method), std::move(handler)).second;
 }
 ServiceResult invoke(std::uint64_t service, std::uint32_t method, std::span<const std::uint8_t> request) const {
  if (request.size() > limit_) return {ServiceStatus::request_too_large, {}};
  auto it = handlers_.find({service, method});
  if (it == handlers_.end()) return {};
  try {
   auto handler = it->second;
   auto result = handler(request);
   if (result.bytes.size() > limit_) return {ServiceStatus::response_too_large, {}};
   if (result.status != ServiceStatus::ok) result.bytes.clear();
   return result;
  } catch (...) { return {ServiceStatus::failed, {}}; }
 }
private:
 std::size_t limit_;
 std::map<std::pair<std::uint64_t, std::uint32_t>, Handler> handlers_;
};
}
