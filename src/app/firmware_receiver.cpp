#include "app/firmware_receiver.h"

#include <cctype>
#include <cstring>

namespace app {

bool isMd5(const char * text) {
    size_t length = 0;
    while (isxdigit(static_cast<unsigned char>(text[length]))) {
        length++;
    }
    return length == 32 && text[length] == '\0';
}

FirmwareError FirmwareReceiver::begin(size_t size, const char * md5) {
    if (md5[0] && !isMd5(md5)) {
        return FirmwareError::Md5;
    }
    if (size == 0 || size > target_.capacity()) {
        return FirmwareError::Size;
    }
    for (size_t i = 0; i < sizeof(md5_) - 1 && md5[i]; i++) {
        md5_[i] = static_cast<char>(tolower(static_cast<unsigned char>(md5[i])));
    }
    remaining_ = size;
    open_      = target_.begin();
    return open_ ? FirmwareError::None : FirmwareError::Write;
}

FirmwareError FirmwareReceiver::write(const uint8_t * data, size_t size) {
    if (!open_ || size > remaining_) {
        return stop(FirmwareError::Size);
    }
    check_.feed(data, size);
    if (size && !check_.looksLikeImage()) {
        return stop(FirmwareError::File);
    }
    remaining_ -= size;
    return target_.write(data, size) ? FirmwareError::None : stop(FirmwareError::Write);
}

FirmwareError FirmwareReceiver::finish() {
    if (!open_ || remaining_) {
        return stop(FirmwareError::Size);
    }
    if (md5_[0]) {
        uint8_t sum[16];
        target_.md5(sum);
        static constexpr char kDigits[] = "0123456789abcdef";
        for (size_t i = 0; i < sizeof(sum); i++) {
            if (md5_[2 * i] != kDigits[sum[i] >> 4] || md5_[2 * i + 1] != kDigits[sum[i] & 15]) {
                return stop(FirmwareError::Md5);
            }
        }
    }
    if (!check_.accepted()) {
        return stop(FirmwareError::Board);
    }
    open_ = false;
    return target_.activate() ? FirmwareError::None : FirmwareError::File;
}

void FirmwareReceiver::abort() {
    if (open_) {
        open_ = false;
        target_.abort();
    }
}

FirmwareError FirmwareReceiver::stop(FirmwareError error) {
    abort();
    return error;
}

} // namespace app
