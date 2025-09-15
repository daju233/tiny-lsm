#include "../../include/sst/sst.h"
#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/sst/sst_iterator.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <sys/types.h>

namespace tiny_lsm {

// **************************************************
// SST
// **************************************************

std::shared_ptr<SST> SST::open(size_t sst_id, FileObj file,
                               std::shared_ptr<BlockCache> block_cache) {
  auto sst = std::make_shared<SST>();
  sst->sst_id = sst_id;
  sst->file = std::move(file);
  sst->block_cache = block_cache;

  size_t file_size = sst->file.size();
  // 读取文件末尾的元数据块
  if (file_size < sizeof(uint64_t) * 2 + sizeof(uint32_t) * 2) {
    throw std::runtime_error("Invalid SST file: too small");
  }

  // 0. 读取最大和最小的事务id
  auto max_tranc_id =
      sst->file.read_to_slice(file_size - sizeof(uint64_t), sizeof(uint64_t));
  memcpy(&sst->max_tranc_id_, max_tranc_id.data(), sizeof(uint64_t));

  auto min_tranc_id = sst->file.read_to_slice(file_size - sizeof(uint64_t) * 2,
                                              sizeof(uint64_t));
  memcpy(&sst->min_tranc_id_, min_tranc_id.data(), sizeof(uint64_t));

  // 1. 读取元数据块的偏移量, 最后8字节: 2个 uint32_t,
  // 分别是 meta 和 bloom 的 offset

  auto bloom_offset_bytes = sst->file.read_to_slice(
      file_size - sizeof(uint64_t) * 2 - sizeof(uint32_t), sizeof(uint32_t));
  memcpy(&sst->bloom_offset, bloom_offset_bytes.data(), sizeof(uint32_t));

  auto meta_offset_bytes = sst->file.read_to_slice(
      file_size - sizeof(uint64_t) * 2 - sizeof(uint32_t) * 2,
      sizeof(uint32_t));
  memcpy(&sst->meta_block_offset, meta_offset_bytes.data(), sizeof(uint32_t));

  // 2. 读取 bloom filter
  if (sst->bloom_offset + 2 * sizeof(uint32_t) + 2 * sizeof(uint64_t) <
      file_size) {
    // 布隆过滤器偏移量 + 2*uint32_t 的大小小于文件大小
    // 表示存在布隆过滤器
    uint32_t bloom_size = file_size - sizeof(uint64_t) * 2 - sst->bloom_offset -
                          sizeof(uint32_t) * 2;
    auto bloom_bytes = sst->file.read_to_slice(sst->bloom_offset, bloom_size);

    auto bloom = BloomFilter::decode(bloom_bytes);
    sst->bloom_filter = std::make_shared<BloomFilter>(std::move(bloom));
  }

  // 3. 读取并解码元数据块
  uint32_t meta_size = sst->bloom_offset - sst->meta_block_offset;
  auto meta_bytes = sst->file.read_to_slice(sst->meta_block_offset, meta_size);
  sst->meta_entries = BlockMeta::decode_meta_from_slice(meta_bytes);

  // 4. 设置首尾key
  if (!sst->meta_entries.empty()) {
    sst->first_key = sst->meta_entries.front().first_key;
    sst->last_key = sst->meta_entries.back().last_key;
  }

  return sst;
}

void SST::del_sst() { file.del_file(); }

std::shared_ptr<SST> SST::create_sst_with_meta_only(
    size_t sst_id, size_t file_size, const std::string &first_key,
    const std::string &last_key, std::shared_ptr<BlockCache> block_cache) {
  auto sst = std::make_shared<SST>();
  sst->file.set_size(file_size);
  sst->sst_id = sst_id;
  sst->first_key = first_key;
  sst->last_key = last_key;
  sst->meta_block_offset = 0;
  sst->block_cache = block_cache;

  return sst;
}

std::shared_ptr<Block> SST::read_block(size_t block_idx) {
  // TODO: Lab 3.6 根据 block 的 id 读取一个 `Block`
  if (block_idx >= meta_entries.size()) {
    throw std::out_of_range("Block index out of range");
  }

  // 先从缓存中查找
  // if (block_cache != nullptr) {
  //   auto cache_ptr = block_cache->get(this->sst_id, block_idx);
  //   if (cache_ptr != nullptr) {
  //     return cache_ptr;
  //   }
  // } else {
  //   throw std::runtime_error("Block cache not set");
  // }

  const auto &meta = meta_entries[block_idx];
  size_t block_size;

  // 计算block大小
  if (block_idx == meta_entries.size() - 1) {
    block_size = meta_block_offset - meta.offset;
  } else {
    block_size = meta_entries[block_idx + 1].offset - meta.offset;
  }

  // 读取block数据
  auto block_data = file.read_to_slice(meta.offset, block_size);
  auto block_res = Block::decode(block_data, true);

  // 更新缓存
  // if (block_cache != nullptr) {
  //   block_cache->put(this->sst_id, block_idx, block_res);
  // } else {
  //   throw std::runtime_error("Block cache not set");
  // }
  return block_res;
}

// size_t SST::find_block_idx(const std::string &key) {
//   // 先在布隆过滤器判断key是否存在
//   // TODO: Lab 3.6 二分查找
//   // ? 给定一个 `key`, 返回其所属的 `block` 的索引
//   // ? 如果没有找到包含该 `key` 的 Block，返回-1
//   int left = 0 , right = meta_entries.size()-1;
//   if(key == "key47"){
//     std::cout<<"我草？";
//   }
//   while(left<=right){
//     int mid = left +(right - left) / 2;
//     // std::cout<<mid<<std::endl;
//     auto& cur_block = meta_entries[mid];
//     std::cout<<left<<right<<"查询"<<mid<<"块中"<<key<<" "<<"offset:"<<cur_block.offset<<" "<<"当前block的first_key"<<cur_block.first_key<<" "<<"当前block的last_key"<<cur_block.last_key<<std::endl;
//     if(cur_block.first_key<=key&&cur_block.last_key>=key){
//       return mid;
//     }
//     if(cur_block.first_key>key){
//       right = mid - 1;
//     }
//     if(cur_block.last_key<key){
//       left = mid + 1;
//     }
//   }
//   return -1;
// }

size_t SST::find_block_idx(const std::string &key) {
  // --- 开始日志记录 ---
  // std::cout << "\n--- [DEBUG] Searching for key: " << key << " in SST " << sst_id <<"with " 
  //           << meta_entries.size() << " blocks. ---\n";
  // --- 结束日志记录 ---

  int left = 0, right = meta_entries.size() - 1;
  while (left <= right) {
    int mid = left + (right - left) / 2;
    auto& cur_block = meta_entries[mid];

    // --- 开始日志记录 ---
    // std::cout << "  [Debug][Loop] left=" << left << ", right=" << right << ", mid=" << mid
    //           << " | block_first_key='" << cur_block.first_key << "'"
    //           << " | block_last_key='" << cur_block.last_key << "'\n";
    // --- 结束日志记录 ---
    
    if (cur_block.last_key < key) {
      left = mid + 1;
    } else if (cur_block.first_key > key) {
      right = mid - 1;
    } else {
      // --- 开始日志记录 ---
      // std::cout << "--- [DEBUG] Found! Key is in range of block " << mid << ". ---\n";
      // --- 结束日志记录 ---
      return mid;
    }
  }

  // --- 开始日志记录 ---
  // std::cout << "--- [DEBUG] Not Found! Binary search finished. Returning -1. ---\n";
  // --- 结束日志记录 ---
  return -1;
}

SstIterator SST::get(const std::string &key, uint64_t tranc_id) {
  // TODO: Lab 3.6 根据查询`key`返回一个迭代器
  // ? 如果`key`不存在, 返回一个无效的迭代器即可
  
  // throw std::runtime_error("Not implemented");
  if (key < first_key || key > last_key) {
    return this->end();
  }
  SstIterator it = SstIterator(shared_from_this(),key,max_tranc_id_);
  return it;
}

size_t SST::num_blocks() const { return meta_entries.size(); }

std::string SST::get_first_key() const { return first_key; }

std::string SST::get_last_key() const { return last_key; }

size_t SST::sst_size() const { return file.size(); }

size_t SST::get_sst_id() const { return sst_id; }

SstIterator SST::begin(uint64_t tranc_id) {
  // TODO: Lab 3.6 返回起始位置迭代器
  return SstIterator(shared_from_this(),max_tranc_id_);
}

SstIterator SST::end() {
  // TODO: Lab 3.6 返回终止位置迭代器
  SstIterator it(shared_from_this(), 0);
  it.m_block_idx = meta_entries.size();
  it.m_block_it = nullptr;
  return it;
}

std::pair<uint64_t, uint64_t> SST::get_tranc_id_range() const {
  return std::make_pair(min_tranc_id_, max_tranc_id_);
}

// **************************************************
// SSTBuilder
// **************************************************

SSTBuilder::SSTBuilder(size_t block_size, bool has_bloom) : block(block_size) {
  // 初始化第一个block
  if (has_bloom) {
    bloom_filter = std::make_shared<BloomFilter>(
        TomlConfig::getInstance().getBloomFilterExpectedSize(),
        TomlConfig::getInstance().getBloomFilterExpectedErrorRate());
  }
  meta_entries.clear();
  data.clear();
  first_key.clear();
  last_key.clear();
}

// void SSTBuilder::add(const std::string &key, const std::string &value,
//   uint64_t tranc_id) {
// // TODO: Lab 3.5 添加键值对
// if(first_key.empty()){
// first_key = key;
// }
// // !连续出现相同的 key 必须位于 同一个 block 中
// bool force_write = key == last_key;
// bool add_success = block.add_entry(key, value, tranc_id, force_write);
// if(add_success){
// last_key = key;
// return;
// }
// finish_block();//不成功就是满了 就构造块
// block.add_entry(key, value, tranc_id, force_write);
// first_key = key;
// last_key = key;

// }


void SSTBuilder::add(const std::string &key, const std::string &value,
                     uint64_t tranc_id) {
  // 如果整个 SST 都还没有第一个 key，就设置它
  if (first_key.empty()) {
    first_key = key;
  }

  // !连续出现相同的 key 必须位于 同一个 block 中
  bool force_write = key == last_key;

  // 尝试向当前 block 添加数据
  if (block.add_entry(key, value, tranc_id, force_write)) {
    // 添加成功，只需更新 last_key 并返回
    last_key = key;
    return;
  }

  // --- 如果代码运行到这里，说明当前 block 满了 ---

  // 1. 将已满的旧块刷盘，并清空 this->block
  finish_block();

  // 2. 开始一个新的 block，并将当前键作为新块的第一个键
  first_key = key;
  last_key = key;

  // 3. 【关键修复】再次尝试添加，并检查返回值
  //    因为 block 刚刚被清空，这次添加不应该失败。
  //    如果失败了，说明这个键值对本身就大到无法装入一个空块，这是严重错误。
  if (!block.add_entry(key, value, tranc_id, force_write)) {
    throw std::runtime_error("SSTBuilder::add FATAL: Entry with key '" + key + "' is too large to fit in a single empty block.");
  }
}
size_t SSTBuilder::estimated_size() const { return data.size(); }

void SSTBuilder::finish_block() {
  // TODO: Lab 3.5 构建块
  // ? 当 add 函数发现当前的`block`容量超出阈值时，需要将其编码到`data`，并清空`block`
  // block = Block{};
  auto old_block = std::move(block);
  auto encoded = old_block.encode();
  //!构建块后要向sst写入meta信息
  meta_entries.emplace_back(data.size(), first_key, last_key);

  auto block_hash = static_cast<uint32_t>(std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char *>(encoded.data()),encoded.size())));
  
  // 预分配空间并添加数据
  data.reserve(data.size()+encoded.size()+sizeof(uint32_t));
  data.insert(data.end(),encoded.begin(),encoded.end());
  data.resize(data.size() + sizeof(uint32_t));
  memcpy(data.data() + data.size() - sizeof(uint32_t), &block_hash,
  sizeof(uint32_t));

}

std::shared_ptr<SST>
SSTBuilder::build(size_t sst_id, const std::string &path,
                  std::shared_ptr<BlockCache> block_cache) {
  // TODO 3.5 构建一个SST
  
  //!构建最后一个块
  if (!block.is_empty()) {
  finish_block();
  }

  if(meta_entries.empty()){
    throw std::runtime_error("元数据为空,不能构建SST");
  }

  //构建元数据，元数据放在数据后面
  std::vector<uint8_t> meta_block;
  BlockMeta::encode_meta_to_slice(meta_entries, meta_block);

  uint32_t meta_offset = data.size();

  // * ------------------------------------------------------------------------
  // * | data block | ... | data block |    metadata   | metadata offset (32) |
  // * ------------------------------------------------------------------------

  // 构建完整的文件内容
   // 1. 已有的数据块
  std::vector<uint8_t> file_content = std::move(data);

  // 2. 添加元数据块
  file_content.insert(file_content.end(),meta_block.begin(),meta_block.end());

  // 3. 编码布隆过滤器
  uint32_t bloom_offset = file_content.size();
  if (bloom_filter != nullptr) {
    auto bf_data = bloom_filter->encode();
    file_content.insert(file_content.end(), bf_data.begin(), bf_data.end());
  }

  auto extra_len = sizeof(uint32_t) * 2 + sizeof(uint64_t) * 2;
  file_content.resize(file_content.size() + extra_len);
  // // sizeof(uint32_t) * 2  表示: 元数据块的偏移量, 布隆过滤器偏移量,
  // // sizeof(uint64_t) * 2  表示: 最小事务id,, 最大事务id
//4. 添加元数据块偏移量
  memcpy(file_content.data()+file_content.size()-extra_len, &meta_offset, sizeof(uint32_t));


    // 5. 添加布隆过滤器偏移量
  memcpy(file_content.data() + file_content.size() - extra_len +
             sizeof(uint32_t),
         &bloom_offset, sizeof(uint32_t));

  // 6. 添加最大和最小的事务id
  memcpy(file_content.data() + file_content.size() - sizeof(uint64_t) * 2,
         &min_tranc_id_, sizeof(uint64_t));
  memcpy(file_content.data() + file_content.size() - sizeof(uint64_t),
         &max_tranc_id_, sizeof(uint64_t));
  // 创建文件
  FileObj file = FileObj::create_and_write(path, file_content);

  auto res = std::make_shared<SST>();

  res->sst_id = sst_id;
  //!SST->file就是所有当前SST所应该拥有的blockdata、metadata、hash
  res->file = std::move(file);
  res->first_key = meta_entries.front().first_key;
  res->last_key = meta_entries.back().last_key;
  res->meta_block_offset = meta_offset;
  // res->bloom_filter = this->bloom_filter;
  // res->bloom_offset = bloom_offset;
  res->meta_entries = std::move(meta_entries);
  // res->block_cache = block_cache;
  res->max_tranc_id_ = max_tranc_id_;
  res->min_tranc_id_ = min_tranc_id_;
  return res;
}
} // namespace tiny_lsm