#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cstdint>
#include <cstring>
#include <stdexcept>

// 辅助函数：从流中读取固定字节数到目标变量
template<typename T>
void read_fixed(std::ifstream& file, T& value) {
    file.read(reinterpret_cast<char*>(&value), sizeof(T));
    if (!file) throw std::runtime_error("Failed to read fixed-size data.");
}

// 读取变长字符串
std::string read_string(std::ifstream& file, uint16_t len) {
    std::string str(len, '\0');
    if (len > 0) {
        file.read(&str[0], len);
        if (!file) throw std::runtime_error("Failed to read string data.");
    }
    return str;
}

// Entry 结构体
struct Entry {
    uint16_t key_len;
    std::string key;
    uint16_t value_len;
    std::string value;
    uint64_t tranc_id;

    void print() const {
        std::cout << "Key: \"" << key << "\" (len=" << key_len
                  << "), Value: \"" << value << "\" (len=" << value_len
                  << "), TrancID: " << tranc_id << "\n";
    }
};

// Block 结构体
struct Block {
    std::vector<Entry> entries;
    std::vector<uint16_t> offsets; // Offset 区
    uint16_t entry_num;
    uint32_t hash;

    void print() const {
        std::cout << "=== Block ===\n";
        std::cout << "Entry Count: " << entry_num << ", Hash: " << hash << "\n";
        for (size_t i = 0; i < entries.size(); ++i) {
            std::cout << "Entry " << i << ": ";
            entries[i].print();
        }
        std::cout << "Offsets: ";
        for (auto off : offsets) std::cout << off << " ";
        std::cout << "\n";
    }
};

// BlockMetaEntry 结构体
struct BlockMetaEntry {
    uint32_t offset;
    uint16_t first_key_len;
    std::string first_key;
    uint16_t last_key_len;
    std::string last_key;

    void print() const {
        std::cout << "Offset: " << offset
                  << ", FirstKey: \"" << first_key << "\" (len=" << first_key_len
                  << "), LastKey: \"" << last_key << "\" (len=" << last_key_len << ")\n";
    }
};

// BlockMeta 区
struct BlockMeta {
    uint32_t num_entries;
    std::vector<BlockMetaEntry> entries;
    uint32_t hash;

    void print() const {
        std::cout << "=== Block Meta ===\n";
        std::cout << "Num Entries: " << num_entries << ", Hash: " << hash << "\n";
        for (size_t i = 0; i < entries.size(); ++i) {
            std::cout << "Meta[" << i << "]: ";
            entries[i].print();
        }
    }
};

// BloomFilter 结构体
struct BloomFilter {
    size_t expected_elements;
    double false_positive_rate;
    size_t num_bits;
    size_t num_hashes;
    std::vector<uint8_t> bits;

    void print() const {
        std::cout << "=== Bloom Filter ===\n";
        std::cout << "Expected Elements: " << expected_elements << "\n";
        std::cout << "False Positive Rate: " << false_positive_rate << "\n";
        std::cout << "Num Bits: " << num_bits << ", Num Hashes: " << num_hashes << "\n";
        std::cout << "Bits Size (bytes): " << bits.size() << "\n";
    }
};

// Extra Information 结构体
struct ExtraInfo {
    uint32_t meta_offset;
    uint32_t bloom_offset;
    uint64_t min_tranc_id;
    uint64_t max_tranc_id;

    void print() const {
        std::cout << "=== Extra Info ===\n";
        std::cout << "Meta Offset: " << meta_offset << "\n";
        std::cout << "Bloom Offset: " << bloom_offset << "\n";
        std::cout << "Min Tranc ID: " << min_tranc_id << "\n";
        std::cout << "Max Tranc ID: " << max_tranc_id << "\n";
    }
};

// 主解析器类
class SSTParser {
private:
    std::string filename;
    std::ifstream file;

public:
    SSTParser(const std::string& fname) : filename(fname) {
        file.open(filename, std::ios::binary);
        if (!file) {
            throw std::runtime_error("Cannot open file: " + filename);
        }
    }

    ~SSTParser() {
        if (file.is_open()) file.close();
    }

    // 解析 Block Section（需传入 Block 数量，或从 Meta 区获取）
    std::vector<Block> parseBlocks(size_t block_count) {
        std::vector<Block> blocks;
        for (size_t i = 0; i < block_count; ++i) {
            Block block;

            // 先读 entry_num
            read_fixed(file, block.entry_num);

            // 计算 Data 区总大小
            size_t data_size = 0;
            std::vector<std::pair<uint16_t, uint16_t>> key_val_lens; // 临时存储 len 用于后续读取 offsets
            for (uint16_t j = 0; j < block.entry_num; ++j) {
                uint16_t klen, vlen;
                read_fixed(file, klen);
                read_fixed(file, vlen);
                key_val_lens.emplace_back(klen, vlen);
                data_size += 2 + klen + 2 + vlen + 8; // key_len + key + value_len + value + tranc_id
            }

            // 回退，重新读取 Data 区
            file.seekg(-static_cast<int>(sizeof(uint16_t) * 2 * block.entry_num), std::ios::cur);

            // 读取所有 Entry
            for (uint16_t j = 0; j < block.entry_num; ++j) {
                Entry e;
                read_fixed(file, e.key_len);
                e.key = read_string(file, e.key_len);
                read_fixed(file, e.value_len);
                e.value = read_string(file, e.value_len);
                read_fixed(file, e.tranc_id);
                block.entries.push_back(e);
            }

            // 读取 Offset 区
            block.offsets.resize(block.entry_num);
            for (uint16_t j = 0; j < block.entry_num; ++j) {
                read_fixed(file, block.offsets[j]);
            }

            // 读取 entry_num（再次，格式中写在 Offset 后）
            uint16_t entry_num_check;
            read_fixed(file, entry_num_check);
            if (entry_num_check != block.entry_num) {
                throw std::runtime_error("Block entry_num mismatch!");
            }

            // 读取 Hash
            read_fixed(file, block.hash);

            blocks.push_back(std::move(block));
        }
        return blocks;
    }

    // 解析 Block Meta 区
    BlockMeta parseBlockMeta() {
        BlockMeta meta;
        read_fixed(file, meta.num_entries);

        for (uint32_t i = 0; i < meta.num_entries; ++i) {
            BlockMetaEntry e;
            read_fixed(file, e.offset);
            read_fixed(file, e.first_key_len);
            e.first_key = read_string(file, e.first_key_len);
            read_fixed(file, e.last_key_len);
            e.last_key = read_string(file, e.last_key_len);
            meta.entries.push_back(std::move(e));
        }

        read_fixed(file, meta.hash);
        return meta;
    }

    // 解析 Bloom 区
    BloomFilter parseBloomFilter() {
        BloomFilter bf;
        read_fixed(file, bf.expected_elements);
        read_fixed(file, bf.false_positive_rate);
        read_fixed(file, bf.num_bits);
        read_fixed(file, bf.num_hashes);

        size_t bits_bytes = (bf.num_bits + 7) / 8;
        bf.bits.resize(bits_bytes);
        if (bits_bytes > 0) {
            file.read(reinterpret_cast<char*>(bf.bits.data()), bits_bytes);
            if (!file) throw std::runtime_error("Failed to read Bloom bits.");
        }

        return bf;
    }

    // 解析 Extra Information 区
    ExtraInfo parseExtraInfo() {
        ExtraInfo ei;
        read_fixed(file, ei.meta_offset);
        read_fixed(file, ei.bloom_offset);
        read_fixed(file, ei.min_tranc_id);
        read_fixed(file, ei.max_tranc_id);
        return ei;
    }

    // 完整解析流程（假设文件结构顺序为：Blocks → BlockMeta → Bloom → ExtraInfo）
    // 但根据你的格式，ExtraInfo 在最后，且包含 Meta/Bloom 的偏移量，
    // 所以我们先跳到文件末尾读 ExtraInfo，再跳转读 Meta 和 Bloom，最后读 Blocks
    void parseFull() {
        // 先定位到文件末尾，读取 ExtraInfo（固定 4+4+8+8 = 24 Bytes）
        file.seekg(-24, std::ios::end);
        ExtraInfo ei = parseExtraInfo();
        ei.print();

        // 跳转到 Bloom 区
        file.seekg(ei.bloom_offset, std::ios::beg);
        BloomFilter bf = parseBloomFilter();
        bf.print();

        // 跳转到 Block Meta 区
        file.seekg(ei.meta_offset, std::ios::beg);
        BlockMeta meta = parseBlockMeta();
        meta.print();

        // 跳转到开头，解析 Blocks（Block 数量 = meta.num_entries）
        file.seekg(0, std::ios::beg);
        auto blocks = parseBlocks(meta.num_entries);
        for (size_t i = 0; i < blocks.size(); ++i) {
            std::cout << "\n--- Block " << i << " ---\n";
            blocks[i].print();
        }

        std::cout << "\n✅ SST 解析完成！\n";
    }
};

// 使用示例
int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <sst_file_path>\n";
        return 1;
    }

    try {
        SSTParser parser(argv[1]);
        parser.parseFull();
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
