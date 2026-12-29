#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "Md5.h"
#include "app/updater.h"

/// Nachgestellte Releases im Speicher, keine Netzwerkverbindung
class MockDownloader : public app::Downloader {
  public:
    std::map<std::string, std::string> files; ///< Adresse -> Inhalt, alles andere ergibt 404
    std::vector<std::string>           opened;
    bool                               offline  = false;
    size_t                             cutAfter = SIZE_MAX; ///< Verbindung reißt nach so vielen Byte ab
    int                                openCount = 0; ///< offene Verbindungen, muss am Ende 0 sein

    int open(const char * url) override {
        opened.push_back(url);
        openCount++;
        if (offline) {
            return -1;
        }
        const auto found = files.find(url);
        body_            = Body{};
        if (found == files.end()) {
            return 404;
        }
        body_.text = found->second;
        body_.end  = std::min(cutAfter, body_.text.size());
        return 200;
    }
    size_t size() override {
        return body_.text.size();
    }
    core::BodyReader & body() override {
        return body_;
    }
    void close() override {
        openCount--;
    }

    /// Release wie von scripts/build_release.py
    void addRelease(const std::string & base, const std::string & tag, const std::string & version, const std::string & board, const std::string & image) {
        const std::string name = "EMS-RCxx-" + version + "-" + board + ".bin";
        files[base + (tag == "dev" ? "download/dev" : "latest/download") + "/firmware.json"] =
            R"({"version":")" + version + R"(","date":"2026-12-29","files":{"ANDERES":{"file":"x.bin","size":1,"md5":"0"},")" + board + R"(":{"file":")" + name
            + R"(","size":)" + std::to_string(image.size()) + R"(,"md5":")" + md5Text(image) + "\"}}}";
        files[base + "download/" + tag + "/" + name] = image;
    }

  private:
    struct Body : core::BodyReader {
        std::string text;
        size_t      pos = 0;
        size_t      end = 0;

        int read() override {
            return pos < end ? static_cast<unsigned char>(text[pos++]) : -1;
        }
        size_t readBytes(char * buffer, size_t count) override {
            const size_t n = std::min({count, end - pos, size_t{700}}); // wie im Netz: weniger als gewünscht
            memcpy(buffer, text.data() + pos, n);
            pos += n;
            return n;
        }
    };
    Body body_;
};

class MockFirmwareTarget : public app::FirmwareTarget {
  public:
    std::string written;
    size_t      room      = 1000 * 1000;
    size_t      failAfter = SIZE_MAX;
    bool        imageOk   = true;
    bool        active    = false; ///< neue Firmware würde starten
    int         begins    = 0;
    int         aborts    = 0;

    size_t capacity() override {
        return room;
    }
    bool begin() override {
        begins++;
        written.clear();
        return true;
    }
    bool write(const uint8_t * data, size_t size) override {
        written.append(reinterpret_cast<const char *>(data), size);
        return written.size() <= failAfter;
    }
    void md5(uint8_t (&out)[16]) override {
        md5Of(written, out);
    }
    bool activate() override {
        active = imageOk;
        return imageOk;
    }
    void abort() override {
        aborts++;
    }
};
