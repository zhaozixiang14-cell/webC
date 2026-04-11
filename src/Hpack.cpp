#include "../include/Hpack.h"

namespace crow {

bool HpackDecoder::decode(const uint8_t* data, size_t length,
    std::unordered_map<std::string, std::string>& headers) {
    const uint8_t* ptr = data;
    size_t remaining = length;
    while (remaining > 0) {
        if (!decode_field(ptr, remaining, headers)) {
            return false;
        }
    }
    return true;
}

bool HpackDecoder::decode_field(const uint8_t*& data, size_t& remaining,
    std::unordered_map<std::string, std::string>& headers) {
    if (remaining == 0) return false;

    uint8_t first_byte = data[0];

    if ((first_byte & 0x80) != 0) {
        uint64_t index = read_integer(data, remaining, 7);
        std::string name, value;
        if (get_indexed_field(index, name, value)) {
            headers[name] = value;
            return true;
        }
        return false;
    }

    std::string name, value;

    if ((first_byte & 0xC0) == 0x40) {
        uint64_t index = read_integer(data, remaining, 6);
        if (!get_indexed_field(index, name, value)) {
            name = read_string(data, remaining);
        }
        value = read_string(data, remaining);
        headers[name] = value;
        add_to_dynamic_table(name, value);
        return true;
    }

    if ((first_byte & 0xF0) == 0x00) {
        uint64_t index = read_integer(data, remaining, 4);
        if (!get_indexed_field(index, name, value)) {
            name = read_string(data, remaining);
        }
        value = read_string(data, remaining);
        headers[name] = value;
        return true;
    }

    if ((first_byte & 0xF0) == 0x10) {
        uint64_t index = read_integer(data, remaining, 4);
        if (!get_indexed_field(index, name, value)) {
            name = read_string(data, remaining);
        }
        value = read_string(data, remaining);
        headers[name] = value;
        return true;
    }

    return false;
}

uint64_t HpackDecoder::read_integer(const uint8_t*& data, size_t& remaining,
    uint8_t prefix_bits) {
    if (remaining == 0) return 0;

    uint8_t mask = (1 << prefix_bits) - 1;
    uint64_t value = data[0] & mask;

    if (value == mask) {
        if (remaining < 2) return 0;
        uint64_t m = 0;
        size_t bytes_read = 1;

        while (bytes_read < remaining) {
            if (bytes_read > 5) return 0;

            uint8_t b = data[bytes_read];
            value += (b & 0x7F) * (1ULL << m);
            m += 7;

            bytes_read++;
            if ((b & 0x80) == 0) break;
        }
        data += bytes_read;
        remaining -= bytes_read;
        return value;
    } else {
        data++;
        remaining--;
        return value;
    }
}

std::string HpackDecoder::read_string(const uint8_t*& data, size_t& remaining) {
    if (remaining == 0) return "";
    bool huffman = (data[0] & 0x80) != 0;
    uint64_t length = read_integer(data, remaining, 7);

    if (length > remaining) return "";

    std::string result;
    if (huffman) {
        result = huffman_decode(data, length);
    } else {
        result.assign(reinterpret_cast<const char*>(data), length);
    }

    data += length;
    remaining -= length;
    return result;
}

bool HpackDecoder::get_indexed_field(uint64_t index,
    std::string& name, std::string& value) {
    if (index == 0) return false;

    if (index <= static_table.size() - 1) {
        name = static_table[index].first;
        value = static_table[index].second;
        return true;
    }

    size_t dynamic_index = index - static_table.size() + 1;
    if (dynamic_index > 0 && dynamic_index <= dynamic_table_.size()) {
        const auto& entry = dynamic_table_[dynamic_table_.size() - dynamic_index];
        name = entry.first;
        value = entry.second;
        return true;
    }

    return false;
}

void HpackDecoder::add_to_dynamic_table(const std::string& name, const std::string& value) {
    size_t entry_size = name.size() + value.size() + 32;

    while (!dynamic_table_.empty() &&
        (dynamic_table_size_ + entry_size) > max_dynamic_table_size_) {
        const auto& oldest = dynamic_table_.back();
        size_t oldest_size = oldest.first.size() + oldest.second.size() + 32;
        dynamic_table_size_ -= oldest_size;
        dynamic_table_.pop_back();
    }

    if (entry_size <= max_dynamic_table_size_) {
        dynamic_table_.insert(dynamic_table_.begin(), { name, value });
        dynamic_table_size_ += entry_size;
    }
}

std::string HpackDecoder::huffman_decode(const uint8_t* data, size_t length) {
    std::string result;
    uint64_t bit_buffer = 0;
    int bit_count = 0;

    for (size_t i = 0; i < length; ++i) {
        bit_buffer = (bit_buffer << 8) | data[i];
        bit_count += 8;

        while (bit_count >= 5) {
            bool found = false;

            int max_len = std::min(bit_count, 32);
            for (int len = 5; len <= max_len; ++len) {
                uint32_t code = (bit_buffer >> (bit_count - len)) & ((1U << len) - 1);

                for (int c = 0; c < 256; ++c) {
                    if (huffman_codes[c].second == len && huffman_codes[c].first == code) {
                        result += static_cast<char>(c);
                        bit_count -= len;
                        bit_buffer &= ((1ULL << bit_count) - 1);
                        found = true;
                        break;
                    }
                }
                if (found) break;
            }

            if (!found) break;
        }
    }

    return result;
}

std::vector<uint8_t> HpackEncoder::encode(const std::string& name, const std::string& value, bool is_sensitive) {
    std::vector<uint8_t> output;
    uint64_t index = 0;
    bool full_match = false;

    auto method = choose_encoding(name, value, index, full_match);

    if (full_match) {
        write_integer(output, index, 7, 0x80);
    } else {
        if (index != 0) {
            uint8_t prefix = is_sensitive ? 0x10 : 0x40;
            uint8_t prefix_bits = is_sensitive ? 4 : 6;

            write_integer(output, index, prefix_bits, prefix);
            write_string(output, value, true);

            if (!is_sensitive && prefix == 0x40) {
                add_to_dynamic_table(name, value);
            }
        } else {
            uint8_t prefix = is_sensitive ? 0x10 : 0x00;
            write_integer(output, 0, 4, prefix);
            write_string(output, name, true);
            write_string(output, value, true);
        }
    }

    return output;
}

std::vector<uint8_t> HpackEncoder::encode(const std::unordered_map<std::string, std::string>& headers) {
    std::vector<uint8_t> output;

    for (const auto& pair : headers) {
        bool sensitive = sensitive_headers.count(pair.first) > 0;
        auto data = encode(pair.first, pair.second, sensitive);
        output.insert(output.end(), data.begin(), data.end());
    }
    return output;
}

HpackEncoder::EncodingMethod HpackEncoder::choose_encoding(const std::string& name, const std::string& value,
    uint64_t& out_index, bool& out_full_match) {

    out_full_match = false;
    out_index = 0;

    uint64_t full_idx = find_full_match(name, value);
    if (full_idx != 0) {
        out_index = full_idx;
        out_full_match = true;
        return EncodingMethod::INDEXED;
    }

    uint64_t name_idx = find_name_match(name);
    if (name_idx != 0) {
        out_index = name_idx;
        return EncodingMethod::LITERAL_WITH_INDEX;
    }

    return EncodingMethod::LITERAL;
}

uint64_t HpackEncoder::find_full_match(const std::string& name, const std::string& value) {
    for (size_t i = 1; i < static_table.size(); ++i) {
        if (static_table[i].first == name && static_table[i].second == value) {
            return i;
        }
    }
    for (size_t i = 0; i < dynamic_table_.size(); ++i) {
        if (dynamic_table_[i].first == name && dynamic_table_[i].second == value) {
            return static_table.size() + i;
        }
    }
    return 0;
}

uint64_t HpackEncoder::find_name_match(const std::string& name) {
    for (size_t i = 1; i < static_table.size(); ++i) {
        if (static_table[i].first == name) {
            return i;
        }
    }
    for (size_t i = 0; i < dynamic_table_.size(); ++i) {
        if (dynamic_table_[i].first == name) {
            return static_table.size() + i;
        }
    }
    return 0;
}

void HpackEncoder::write_integer(std::vector<uint8_t>& output, uint64_t value,
    uint8_t prefix_bits, uint8_t first_byte) {
    uint8_t mask = (1 << prefix_bits) - 1;

    if (value < mask) {
        output.push_back(first_byte | static_cast<uint8_t>(value));
    } else {
        output.push_back(first_byte | mask);
        value -= mask;

        while (value >= 128) {
            output.push_back(static_cast<uint8_t>(value % 128) | 0x80);
            value /= 128;
        }
        output.push_back(static_cast<uint8_t>(value));
    }
}

void HpackEncoder::write_string(std::vector<uint8_t>& output, const std::string& str, bool huffman) {
    if (huffman) {
        auto huff_data = huffman_encode(str);
        write_integer(output, huff_data.size(), 7, 0x80);
        output.insert(output.end(), huff_data.begin(), huff_data.end());
    } else {
        write_integer(output, str.size(), 7, 0x00);
        output.insert(output.end(), str.begin(), str.end());
    }
}

std::vector<uint8_t> HpackEncoder::huffman_encode(const std::string& str) {
    std::vector<uint8_t> result;
    uint64_t bit_buf = 0;
    int bit_count = 0;

    for (uint8_t c : str) {
        const auto& code = huffman_codes[c];
        uint32_t bits = code.first;
        int len = code.second;

        bit_buf = (bit_buf << len) | bits;
        bit_count += len;

        while (bit_count >= 8) {
            bit_count -= 8;
            result.push_back(static_cast<uint8_t>((bit_buf >> bit_count) & 0xFF));
        }
    }

    if (bit_count > 0) {
        uint32_t eos_code = huffman_codes[256].first;
        int eos_len = huffman_codes[256].second;

        int fill_bits = 8 - bit_count;
        uint32_t fill_mask = (1U << fill_bits) - 1;
        uint32_t fill = (eos_code >> (eos_len - fill_bits)) & fill_mask;

        bit_buf = (bit_buf << fill_bits) | fill;
        result.push_back(static_cast<uint8_t>(bit_buf & 0xFF));
    }

    return result;
}

void HpackEncoder::add_to_dynamic_table(const std::string& name, const std::string& value) {
    size_t entry_size = name.size() + value.size() + 32;

    while (!dynamic_table_.empty() &&
        (dynamic_table_size_ + entry_size) > max_dynamic_table_size_) {
        const auto& oldest = dynamic_table_.back();
        size_t oldest_size = oldest.first.size() + oldest.second.size() + 32;
        dynamic_table_size_ -= oldest_size;
        dynamic_table_.pop_back();
    }

    if (entry_size <= max_dynamic_table_size_) {
        dynamic_table_.insert(dynamic_table_.begin(), { name, value });
        dynamic_table_size_ += entry_size;
    }
}

} // namespace crow