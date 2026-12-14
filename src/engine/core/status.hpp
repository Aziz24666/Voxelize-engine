#pragma once

#include <string>
#include <utility>

namespace voxelize::core {

enum class StatusCode {
    Ok = 0,
    InvalidArgument,
    AlreadyInitialized,
    InitializationFailed,
    RuntimeError
};

class Status final {
public:
    static Status Ok() { return Status(StatusCode::Ok, {}); }

    static Status Error(StatusCode code, std::string message) {
        return Status(code, std::move(message));
    }

    [[nodiscard]] bool IsOk() const noexcept { return code_ == StatusCode::Ok; }
    [[nodiscard]] explicit operator bool() const noexcept { return IsOk(); }
    [[nodiscard]] StatusCode Code() const noexcept { return code_; }
    [[nodiscard]] const std::string& Message() const noexcept { return message_; }

private:
    Status(StatusCode code, std::string message)
        : code_(code), message_(std::move(message)) {}

    StatusCode code_;
    std::string message_;
};

} // namespace voxelize::core
