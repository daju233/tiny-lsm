#include "../../include/block/blockmeta.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <sys/types.h>

namespace tiny_lsm {
BlockMeta::BlockMeta() : offset(0), first_key(""), last_key("") {}

BlockMeta::BlockMeta(size_t offset, const std::string &first_key,
                     const std::string &last_key)
    : offset(offset), first_key(first_key), last_key(last_key) {}

void BlockMeta::encode_meta_to_slice(std::vector<BlockMeta> &meta_entries,
                                     std::vector<uint8_t> &metadata) {
  // TODO: Lab 3.4 将内存中所有`Blcok`的元数据编码为二进制字节数组
  // ? 输入输出都由参数中的引用给定, 你不需要自己创建`vector`
  //!也就是写入meta section

  // 1. 计算总大小：num_entries(32) + 所有entries的大小 + hash(32)
  uint32_t num_entries = meta_entries.size();
  size_t total_size = sizeof(uint32_t); // num_entries

  for(const auto &meta_entry:meta_entries){
    total_size += sizeof(uint32_t) +      // offset
    sizeof(uint16_t) +                    // first_key_len
    meta_entry.first_key.size() +         // first_key
    sizeof(uint16_t) +                    // last_key_len
    meta_entry.last_key.size();           // last_key
  }
  total_size += sizeof(uint32_t);//hash

  // 2. 分配空间
  metadata.resize(total_size);
  uint8_t *ptr = metadata.data();

  // 3. 写入元素个数
  memcpy(ptr, &num_entries, sizeof(uint32_t));
  ptr += sizeof(uint32_t);

  // 4. 写入每个entry
  for(const auto &entry:meta_entries){
    memcpy(ptr, &entry.offset, sizeof(uint32_t));
    ptr+=sizeof(uint32_t);
    uint16_t first_key_len = entry.first_key.size();
    memcpy(ptr, &first_key_len, sizeof(uint16_t));
    ptr+=sizeof(uint16_t);
    memcpy(ptr, entry.first_key.data(), first_key_len);
    ptr+=first_key_len;
    uint16_t last_key_len = entry.last_key.size();
    memcpy(ptr, &last_key_len, sizeof(uint16_t));
    ptr+=sizeof(uint16_t);
    memcpy(ptr, entry.last_key.data(), last_key_len);
    ptr+=last_key_len;
  }

  const uint8_t *data_start = metadata.data()+sizeof(uint32_t);
  const uint8_t *data_end = ptr;
  size_t data_len = data_end-data_start;

  uint32_t hash = std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char *>(data_start),data_len));
  memcpy(ptr, &hash, sizeof(uint32_t));


  //!直接访问结构体会有内存问题
  // int pos = 0;
  // for(auto meta_entry : meta_entries){
  //   size_t firstLen,secondLen;
  //   memcpy(&firstLen,reinterpret_cast<const char*>(&meta_entry) + sizeof(uint32_t),sizeof(uint16_t));
  //   memcpy(&secondLen,reinterpret_cast<const char*>(&meta_entry) + sizeof(uint32_t)+sizeof(uint16_t)+firstLen,sizeof(uint16_t));
    
  //   size_t len = sizeof(uint32_t)+2*sizeof(uint16_t)+firstLen+secondLen;
  //   metadata.resize(pos+len);
  //   memcpy(metadata.data()+pos, &meta_entry, len);
  //   pos+=len;
  // }
  
}

std::vector<BlockMeta>
BlockMeta::decode_meta_from_slice(const std::vector<uint8_t> &metadata) {
  // TODO: Lab 3.4 将二进制字节数组解码为内存中的`Blcok`元数据
  if(metadata.size()<2*sizeof(uint32_t)){
    //! num_entries(32) + 所有entries的大小(None) + hash(32)
    throw std::runtime_error("容量不够");
  }
  std::vector<BlockMeta> blockmetas;
  uint32_t num_entries;
  const uint8_t *ptr = metadata.data(); 
  std::memcpy(&num_entries, ptr, sizeof(uint32_t));
  ptr+=sizeof(uint32_t);

  for (uint32_t i = 0; i < num_entries; ++i) {
    BlockMeta meta;
    uint32_t offset32;
    memcpy(&offset32, ptr, sizeof(uint32_t));
    meta.offset = offset32;
    ptr += sizeof(uint32_t);

    uint16_t first_key_len;
    std::memcpy(&first_key_len, ptr, sizeof(uint16_t));
    ptr+=sizeof(uint16_t);
    meta.first_key.resize(first_key_len);
    std::memcpy(meta.first_key.data(), ptr, first_key_len);
    ptr+=first_key_len;

    uint16_t last_key_len;
    std::memcpy(&last_key_len, ptr, sizeof(uint16_t));
    ptr+=sizeof(uint16_t);
    meta.last_key.resize(last_key_len);
    std::memcpy(meta.last_key.data(), ptr, last_key_len);
    ptr+=last_key_len;

    blockmetas.push_back(meta);
  }
  const uint8_t * data_start = metadata.data()+sizeof(uint32_t);
  const uint8_t * data_end = ptr;
  size_t data_len = data_end-data_start;

  uint32_t hash = std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char *>(data_start),data_len));
  uint32_t old_hash;
  std::memcpy(&old_hash, ptr, sizeof(uint32_t));
  if(hash!=old_hash){
    throw std::runtime_error("哈希不对");
  }

  return blockmetas;
}
} // namespace tiny_lsm