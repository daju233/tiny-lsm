#include "../../include/lsm/engine.h"
#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/logger/logger.h"
#include "../../include/lsm/level_iterator.h"
#include "../../include/sst/concact_iterator.h"
#include "../../include/sst/sst.h"
#include "../../include/sst/sst_iterator.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace tiny_lsm {

// *********************** LSMEngine ***********************
LSMEngine::LSMEngine(std::string path) : data_dir(path) {
  // 初始化日志
  init_spdlog_file();
  block_cache = nullptr;
  // block_cache = std::make_shared<BlockCache>(
  //   TomlConfig::getInstance().getLsmBlockCacheCapacity(),
  //   TomlConfig::getInstance().getLsmBlockCacheK());
  // TODO: Lab 4.2 引擎初始化
  if (!std::filesystem::exists(path)){
    spdlog::info("LSMEngine--"
      "DB path ndo not exist. Creating data directory: {}",
      path);
    std::filesystem::create_directory(path);
  }else{
    spdlog::info("LSMEngine--"
      "DB path exist. Loading data directory: {} ...",
      path);
      for(const auto &entry : std::filesystem::directory_iterator(path)){
        if(!entry.is_regular_file()){
          continue;
        }
        std::string filename = entry.path().filename().string();
        if (!filename.starts_with("sst_")) {
          continue;
        }
        size_t dot_pos = filename.find('.');
        if (dot_pos == std::string::npos || dot_pos == filename.length() - 1) {
          continue;
        }
        // SST文件名格式为: sst_{id}.level
        std::string level_str = filename.substr(dot_pos+1,filename.length()-1-dot_pos);
        if (level_str.empty()) {
          continue;
        }
        size_t level = std::stoull(level_str);

        std::string id_str = filename.substr(4,dot_pos-4);// 4 for "sst_
        if(id_str.empty()){
          continue;
        }
        size_t sst_id = std::stoull(id_str);

        // 加载SST文件, 初始化时需要加写锁
        std::unique_lock<std::shared_mutex> lock(ssts_mtx); // 写锁

        next_sst_id = std::max(sst_id, next_sst_id);    // 记录目前最大的 sst_id
        cur_max_level = std::max(level, cur_max_level); // 记录目前最大的 level
        std::string sst_path = get_sst_path(sst_id,level);

        //? FileObj 和 直接用FileSystem的区别是？
        auto sst = SST::open(sst_id,FileObj::open(sst_path,false),block_cache);
        spdlog::info("LSMEngine--"
          "Loaded SST: {} successfully!",
          sst_path);
          //? ssts是？
        ssts[sst_id] = sst;

        //? level_sst_ids是？用push_back的原因是？level0不是id越大就越靠前吗？
        level_sst_ids[level].push_back(sst_id);
      } 
      for(auto &[level,sst_id_list]:level_sst_ids){
        std::sort(sst_id_list.begin(),sst_id_list.end());
        if (level == 0){
          std::reverse(sst_id_list.begin(),sst_id_list.end());
        }
      }
  }
}

LSMEngine::~LSMEngine() = default;

std::optional<std::pair<std::string, uint64_t>>
LSMEngine::get(const std::string &key, uint64_t tranc_id) {
  // TODO: Lab 4.2 查询
  std::unique_lock<std::shared_mutex> lock(ssts_mtx);
  auto value = memtable.get(key,tranc_id);
  if(value.is_valid()){
    return std::make_pair(value.get_value(),value.get_tranc_id() );
  }
  auto res = sst_get_(key, tranc_id);
  if(res.has_value()){
    return res;
  }
  return std::nullopt;
}

std::vector<
    std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>>
LSMEngine::get_batch(const std::vector<std::string> &keys, uint64_t tranc_id) {
  // TODO: Lab 4.2 批量查询
  std::vector<
    std::pair<std::string, std::optional<std::pair<std::string, uint64_t>>>> res;
  for(const std::string& key: keys){
    auto entry = get(key,tranc_id);
    if(entry.has_value()){
      std::make_optional(entry);
      res.emplace_back(std::make_pair(key,entry));
    }else{
      res.emplace_back(std::make_pair(key,std::nullopt));
    }
  }
  return res;
}

std::optional<std::pair<std::string, uint64_t>>
LSMEngine::sst_get_(const std::string &key, uint64_t tranc_id) {
  // TODO: Lab 4.2 sst 内部查询
  for (auto sst : ssts) {
    auto res = sst.second->get(key, tranc_id);
    if(res.is_end()){
      return std::nullopt;
    }
    return std::make_pair(res.value(),res.get_tranc_id() );
  }
  return std::nullopt;
}

uint64_t LSMEngine::put(const std::string &key, const std::string &value,
                        uint64_t tranc_id) {
  // TODO: Lab 4.1 插入
  // ? 由于 put 操作可能触发 flush
  // ? 如果触发了 flush 则返回新刷盘的 sst 的 id
  // ? 在没有实现  flush 的情况下，你返回 0即可
  size_t sst_id = 0;
  memtable.put(key, value, tranc_id);
  if(memtable.get_total_size()>=TomlConfig::getInstance().getLsmPerMemSizeLimit()){
    sst_id = flush();
  }
  return sst_id;
}

uint64_t LSMEngine::put_batch(
    const std::vector<std::pair<std::string, std::string>> &kvs,
    uint64_t tranc_id) {
  // TODO: Lab 4.1 批量插入
  // ? 由于 put 操作可能触发 flush
  // ? 如果触发了 flush 则返回新刷盘的 sst 的 id
  // ? 在没有实现  flush 的情况下，你返回 0即可
  // for (int i = 0;i<= kvs.size();++i) {
  //   sst_id = put(kvs[i].first, kvs[i].second, tranc_id);
  // }
  int sst_id = 0;
  memtable.put_batch(kvs,tranc_id);

  if(memtable.get_total_size()>=TomlConfig::getInstance().getLsmPerMemSizeLimit()){
    sst_id = flush();
  }
  return sst_id;
}
uint64_t LSMEngine::remove(const std::string &key, uint64_t tranc_id) {
  // TODO: Lab 4.1 删除
  // ? 在 LSM 中，删除实际上是插入一个空值
  // ? 由于 put 操作可能触发 flush
  // ? 如果触发了 flush 则返回新刷盘的 sst 的 id
  // ? 在没有实现  flush 的情况下，你返回 0即可
  int sst_id = 0;
  memtable.remove(key, tranc_id);
  if(memtable.get_total_size()>=TomlConfig::getInstance().getLsmPerMemSizeLimit()){
    sst_id = flush();
  }
  return sst_id;
}

uint64_t LSMEngine::remove_batch(const std::vector<std::string> &keys,
                                 uint64_t tranc_id) {
  // TODO: Lab 4.1 批量删除
  // ? 在 LSM 中，删除实际上是插入一个空值
  // ? 由于 put 操作可能触发 flush
  // ? 如果触发了 flush 则返回新刷盘的 sst 的 id
  // ? 在没有实现  flush 的情况下，你返回 0即可
  int sst_id = 0;
  memtable.remove_batch(keys, tranc_id);
  if(memtable.get_total_size()>=TomlConfig::getInstance().getLsmPerMemSizeLimit()){
    sst_id = flush();
  }
  return sst_id;
}

void LSMEngine::clear() {
  memtable.clear();
  level_sst_ids.clear();
  ssts.clear();
  // 清空当前文件夹的所有内容
  try {
    for (const auto &entry : std::filesystem::directory_iterator(data_dir)) {
      if (!entry.is_regular_file()) {
        continue;
      }
      std::filesystem::remove(entry.path());

      spdlog::info("LSMEngine--"
                   "clear file {} successfully.",
                   entry.path().string());
    }
  } catch (const std::filesystem::filesystem_error &e) {
    // 处理文件系统错误
    spdlog::error("Error clearing directory: {}", e.what());
  }
}

uint64_t LSMEngine::flush() {
  // TODO: Lab 4.1 刷盘形成sst文件
  if (memtable.get_total_size() == 0) {
    return 0;
  }
  std::unique_lock<std::shared_mutex> lock(ssts_mtx);
  size_t new_sst_id = next_sst_id++;
  auto sst_path = get_sst_path(new_sst_id, 0);
  SSTBuilder builder = SSTBuilder(TomlConfig::getInstance().getLsmBlockSize(),true);
  auto new_sst = memtable.flush_last(builder, sst_path, new_sst_id, nullptr);
  ssts[new_sst_id] = new_sst;
  level_sst_ids[0].push_front(new_sst_id);
  return new_sst->get_tranc_id_range().second;
}

std::string LSMEngine::get_sst_path(size_t sst_id, size_t target_level) {
  // sst的文件路径格式为: data_dir/sst_<sst_id>，sst_id格式化为32位数字
  std::stringstream ss;
  ss << data_dir << "/sst_" << std::setfill('0') << std::setw(32) << sst_id
     << '.' << target_level;
  return ss.str();
}

std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>>
LSMEngine::lsm_iters_monotony_predicate(
    uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  // TODO: Lab 4.7 谓词查询
  return std::nullopt;
}

Level_Iterator LSMEngine::begin(uint64_t tranc_id) {
  // TODO: Lab 4.7
  throw std::runtime_error("Not implemented");
}

Level_Iterator LSMEngine::end() {
  // TODO: Lab 4.7
  throw std::runtime_error("Not implemented");
}

void LSMEngine::full_compact(size_t src_level) {
  // TODO: Lab 4.5 负责完成整个 full compact
  // ? 你可能需要控制`Compact`流程需要递归地进行
}

std::vector<std::shared_ptr<SST>>
LSMEngine::full_l0_l1_compact(std::vector<size_t> &l0_ids,
                              std::vector<size_t> &l1_ids) {
  // TODO: Lab 4.5 负责完成 l0 和 l1 的 full compact
  return {};
}

std::vector<std::shared_ptr<SST>>
LSMEngine::full_common_compact(std::vector<size_t> &lx_ids,
                               std::vector<size_t> &ly_ids, size_t level_y) {
  // TODO: Lab 4.5 负责完成其他相邻 level 的 full compact

  return {};
}

std::vector<std::shared_ptr<SST>>
LSMEngine::gen_sst_from_iter(BaseIterator &iter, size_t target_sst_size,
                             size_t target_level) {
  // TODO: Lab 4.5 实现从迭代器构造新的 SST

  return {};
}

size_t LSMEngine::get_sst_size(size_t level) {
  if (level == 0) {
    return TomlConfig::getInstance().getLsmPerMemSizeLimit();
  } else {
    return TomlConfig::getInstance().getLsmPerMemSizeLimit() *
           static_cast<size_t>(std::pow(
               TomlConfig::getInstance().getLsmSstLevelRatio(), level));
  }
}

// *********************** LSM ***********************
LSM::LSM(std::string path)
    : engine(std::make_shared<LSMEngine>(path)),
      tran_manager_(std::make_shared<TranManager>(path)) {
  // TODO: Lab 5.5 控制WAL重放与组件的初始化
}

LSM::~LSM() {
  flush_all();
  tran_manager_->write_tranc_id_file();
}

std::optional<std::string> LSM::get(const std::string &key, bool tranc_off) {
  auto tranc_id = tranc_off ? 0 : tran_manager_->getNextTransactionId();
  auto res = engine->get(key, tranc_id);

  if (res.has_value()) {
    if(res.value().first.empty()){
      return std::nullopt;
    }else{
      return res.value().first;
    }
  }
  return std::nullopt;
}

std::vector<std::pair<std::string, std::optional<std::string>>>
LSM::get_batch(const std::vector<std::string> &keys) {
  // 1. 获取事务ID
  auto tranc_id = tran_manager_->getNextTransactionId();

  // 2. 调用 engine 的批量查询接口
  auto batch_results = engine->get_batch(keys, tranc_id);

  // 3. 构造最终结果
  std::vector<std::pair<std::string, std::optional<std::string>>> results;
  for (const auto &[key, value] : batch_results) {
    if (value.has_value()) {
      results.emplace_back(key, value->first); // 提取值部分
    } else {
      results.emplace_back(key, std::nullopt); // 键不存在
    }
  }

  return results;
}

void LSM::put(const std::string &key, const std::string &value,
              bool tranc_off) {
  auto tranc_id = tranc_off ? 0 : tran_manager_->getNextTransactionId();
  engine->put(key, value, tranc_id);
}

void LSM::put_batch(
    const std::vector<std::pair<std::string, std::string>> &kvs) {
  auto tranc_id = tran_manager_->getNextTransactionId();
  engine->put_batch(kvs, tranc_id);
}
void LSM::remove(const std::string &key) {
  auto tranc_id = tran_manager_->getNextTransactionId();
  engine->remove(key, tranc_id);
}

void LSM::remove_batch(const std::vector<std::string> &keys) {
  auto tranc_id = tran_manager_->getNextTransactionId();
  engine->remove_batch(keys, tranc_id);
}

void LSM::clear() { engine->clear(); }

void LSM::flush() { auto max_tranc_id = engine->flush(); }

void LSM::flush_all() {
  while (engine->memtable.get_total_size() > 0) {
    auto max_tranc_id = engine->flush();
    tran_manager_->update_max_flushed_tranc_id(max_tranc_id);
  }
}

LSM::LSMIterator LSM::begin(uint64_t tranc_id) {
  return engine->begin(tranc_id);
}

LSM::LSMIterator LSM::end() { return engine->end(); }

std::optional<std::pair<TwoMergeIterator, TwoMergeIterator>>
LSM::lsm_iters_monotony_predicate(
    uint64_t tranc_id, std::function<int(const std::string &)> predicate) {
  return engine->lsm_iters_monotony_predicate(tranc_id, predicate);
}

// 开启一个事务
std::shared_ptr<TranContext>
LSM::begin_tran(const IsolationLevel &isolation_level) {
  // TODO: xx

  return {};
}

void LSM::set_log_level(const std::string &level) { reset_log_level(level); }
} // namespace tiny_lsm