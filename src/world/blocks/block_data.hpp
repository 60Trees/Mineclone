#pragma once

#include <cstdint>
#include <span>
#include <string>

struct BlockDataEntry {
    std::string name;
    uint16_t size;
    uint16_t default_val = 0;
};

struct BlockDataModifier {
    uint16_t& data_bits;
    const std::span<const BlockDataEntry> data_map;

    uint16_t get_offset(std::string_view match) const {
        uint16_t offset = 0;
        constexpr uint16_t null_offset = 16;
        for (const auto& entry : data_map) {
            if (offset >= null_offset) return null_offset;
            if (entry.name == match) return offset;
            offset += entry.size;
        }
        return null_offset;
    }

    uint16_t get_size(std::string_view match) const {
        for (const auto& entry : data_map) {
            if (entry.name == match) return entry.size;
        }
        return 0;
    }

    void write_data(uint16_t offset, uint16_t size, uint16_t data) {
        if (offset >= 16 || size == 0) return;
        const uint16_t mask = ((1u << size) - 1u) << offset;
        data_bits = (data_bits & ~mask) | ((data << offset) & mask);
    }
    uint16_t read_data(uint16_t offset, uint16_t size) const {
        if (offset >= 16 || size == 0) return 0;
        const uint16_t mask = (1u << size) - 1u;
        return (data_bits >> offset) & mask;
    }

    void write_data(std::string_view match, uint16_t data) { write_data(get_offset(match), get_size(match), data); }
    uint16_t read_data(std::string_view match) const { return read_data(get_offset(match), get_size(match)); }

    void reset_to_default() {
        for (uint i = 0; i < data_map.size(); i++) {
            auto& entry = data_map[i];
            write_data(i, entry.size, entry.default_val);
        }
    }
};
