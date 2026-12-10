// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "spec_parser.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace cf_input {

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char ch : s) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out.push_back(ch); break;
        }
    }
    return out;
}

// Minimal recursive-descent helper for extracting flat string/int fields from JSON objects.
class MiniJson {
public:
    explicit MiniJson(const std::string& s) : s_(s) {}

    void skip_ws() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
    }

    bool consume(char c) {
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool peek(char c) {
        skip_ws();
        return pos_ < s_.size() && s_[pos_] == c;
    }

    bool parse_string(std::string& out) {
        skip_ws();
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            char ch = s_[pos_++];
            if (ch == '"') return true;
            if (ch == '\\') {
                if (pos_ >= s_.size()) return false;
                char esc = s_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    default:   out.push_back(esc); break;
                }
            } else {
                out.push_back(ch);
            }
        }
        return false;
    }

    bool parse_int(int32_t& out) {
        skip_ws();
        if (pos_ >= s_.size()) return false;
        size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
            pos_ = start;
            return false;
        }
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
        try {
            long long val = std::stoll(s_.substr(start, pos_ - start));
            out = static_cast<int32_t>(val);
            return true;
        } catch (...) {
            pos_ = start;
            return false;
        }
    }

    bool skip_value() {
        skip_ws();
        if (pos_ >= s_.size()) return false;
        char c = s_[pos_];
        if (c == '"') {
            std::string dummy;
            return parse_string(dummy);
        }
        if (c == '{') {
            ++pos_;
            if (consume('}')) return true;
            while (true) {
                std::string k;
                if (!parse_string(k) || !consume(':') || !skip_value()) return false;
                if (consume(',')) continue;
                return consume('}');
            }
        }
        if (c == '[') {
            ++pos_;
            if (consume(']')) return true;
            while (true) {
                if (!skip_value()) return false;
                if (consume(',')) continue;
                return consume(']');
            }
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            while (pos_ < s_.size() &&
                   (std::isdigit(static_cast<unsigned char>(s_[pos_])) ||
                    s_[pos_] == '-' || s_[pos_] == '+' || s_[pos_] == '.' ||
                    s_[pos_] == 'e' || s_[pos_] == 'E')) {
                ++pos_;
            }
            return true;
        }
        if (s_.compare(pos_, 4, "true") == 0) { pos_ += 4; return true; }
        if (s_.compare(pos_, 5, "false") == 0) { pos_ += 5; return true; }
        if (s_.compare(pos_, 4, "null") == 0) { pos_ += 4; return true; }
        return false;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;
};

struct RawAxis {
    std::string axis;
    int32_t axis_code = -1;
    int32_t min = 0;
    int32_t max = 0;
    bool has_min = false;
    bool has_max = false;
};

bool parse_axis_obj(MiniJson& p, RawAxis& out) {
    if (!p.consume('{')) return false;
    if (p.consume('}')) return true;
    while (true) {
        std::string key;
        if (!p.parse_string(key) || !p.consume(':')) return false;
        if (key == "axis") {
            if (!p.parse_string(out.axis)) return false;
        } else if (key == "axis_code") {
            if (!p.parse_int(out.axis_code)) return false;
        } else if (key == "min") {
            if (!p.parse_int(out.min)) return false;
            out.has_min = true;
        } else if (key == "max") {
            if (!p.parse_int(out.max)) return false;
            out.has_max = true;
        } else {
            if (!p.skip_value()) return false;
        }
        if (p.consume(',')) continue;
        return p.consume('}');
    }
}

}  // namespace

bool parse_touchscreen_spec_json(const std::string& json,
                                 TouchscreenSpec& out,
                                 std::string* err) {
    MiniJson p(json);
    if (!p.consume('{')) {
        if (err) *err = "expected JSON object";
        return false;
    }

    TouchscreenSpec spec;
    AxisRange abs_x{0, 0};
    AxisRange abs_y{0, 0};
    bool have_mt_x = false;
    bool have_mt_y = false;
    bool have_abs_x = false;
    bool have_abs_y = false;
    bool have_axis_info = false;

    if (!p.consume('}')) {
        while (true) {
            std::string key;
            if (!p.parse_string(key) || !p.consume(':')) {
                if (err) *err = "malformed JSON key/colon";
                return false;
            }
            if (key == "name") {
                if (!p.parse_string(spec.name)) {
                    if (err) *err = "invalid 'name' string";
                    return false;
                }
            } else if (key == "axis_info") {
                have_axis_info = true;
                if (!p.consume('[')) {
                    if (err) *err = "expected array for 'axis_info'";
                    return false;
                }
                if (!p.consume(']')) {
                    while (true) {
                        RawAxis ax;
                        if (!parse_axis_obj(p, ax)) {
                            if (err) *err = "malformed object in 'axis_info'";
                            return false;
                        }
                        if (ax.has_min && ax.has_max) {
                            if (ax.axis == "ABS_MT_POSITION_X" || ax.axis_code == ev::kAbsMtPositionX) {
                                spec.x = {ax.min, ax.max};
                                have_mt_x = true;
                            } else if (ax.axis == "ABS_MT_POSITION_Y" || ax.axis_code == ev::kAbsMtPositionY) {
                                spec.y = {ax.min, ax.max};
                                have_mt_y = true;
                            } else if (ax.axis == "ABS_X" || ax.axis_code == ev::kAbsX) {
                                abs_x = {ax.min, ax.max};
                                have_abs_x = true;
                            } else if (ax.axis == "ABS_Y" || ax.axis_code == ev::kAbsY) {
                                abs_y = {ax.min, ax.max};
                                have_abs_y = true;
                            } else if (ax.axis == "ABS_MT_SLOT" || ax.axis_code == ev::kAbsMtSlot) {
                                spec.max_slot = ax.max;
                            } else if (ax.axis == "ABS_MT_TRACKING_ID" || ax.axis_code == ev::kAbsMtTrackingId) {
                                spec.max_tracking_id = ax.max;
                            }
                        }
                        if (p.consume(',')) continue;
                        if (!p.consume(']')) {
                            if (err) *err = "expected ']' closing 'axis_info'";
                            return false;
                        }
                        break;
                    }
                }
            } else {
                if (!p.skip_value()) {
                    if (err) *err = "failed skipping value for key '" + key + "'";
                    return false;
                }
            }
            if (p.consume(',')) continue;
            if (!p.consume('}')) {
                if (err) *err = "expected '}' closing root JSON object";
                return false;
            }
            break;
        }
    }

    if (!have_axis_info) {
        if (err) *err = "missing 'axis_info' array";
        return false;
    }
    if (!have_mt_x && have_abs_x) {
        spec.x = abs_x;
        have_mt_x = true;
    }
    if (!have_mt_y && have_abs_y) {
        spec.y = abs_y;
        have_mt_y = true;
    }
    if (!have_mt_x || !have_mt_y || !spec.x.valid() || !spec.y.valid()) {
        if (err) *err = "missing or invalid X/Y axis ranges in touchscreen spec";
        return false;
    }
    if (spec.max_slot < 0) {
        spec.max_slot = 0;
    }
    out = spec;
    return true;
}

bool parse_touchscreen_spec_file(const std::string& path,
                                 TouchscreenSpec& out,
                                 std::string* err) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        if (err) *err = "failed to open spec file: " + path;
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return parse_touchscreen_spec_json(oss.str(), out, err);
}

std::string format_attach_hello(const AttachHello& hello) {
    std::ostringstream oss;
    oss << "{\"device_config\":\"" << json_escape(hello.device_config)
        << "\",\"kind\":\"" << json_escape(hello.kind)
        << "\",\"index\":" << hello.index << "}\n";
    return oss.str();
}

bool parse_attach_hello(const std::string& line, AttachHello& out, std::string* err) {
    MiniJson p(line);
    if (!p.consume('{')) {
        if (err) *err = "hello must be a JSON object";
        return false;
    }
    AttachHello h;
    bool has_cfg = false;
    if (!p.consume('}')) {
        while (true) {
            std::string key;
            if (!p.parse_string(key) || !p.consume(':')) {
                if (err) *err = "malformed hello JSON";
                return false;
            }
            if (key == "device_config") {
                if (!p.parse_string(h.device_config)) return false;
                has_cfg = true;
            } else if (key == "kind") {
                if (!p.parse_string(h.kind)) return false;
            } else if (key == "index") {
                int32_t idx = 0;
                if (!p.parse_int(idx)) return false;
                h.index = idx;
            } else {
                if (!p.skip_value()) return false;
            }
            if (p.consume(',')) continue;
            if (!p.consume('}')) {
                if (err) *err = "unterminated hello JSON";
                return false;
            }
            break;
        }
    }
    if (!has_cfg) {
        if (err) *err = "hello missing 'device_config'";
        return false;
    }
    out = h;
    return true;
}

}  // namespace cf_input
