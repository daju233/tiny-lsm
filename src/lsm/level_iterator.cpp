#include "../../include/lsm/level_iterator.h"
#include "../../include/lsm/engine.h"
#include "../../include/sst/concact_iterator.h"
#include "../../include/sst/sst.h"
#include "iterator/iterator.h"
#include <cstddef>
#include <memory>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

// TODO: 需要进行单元测试
namespace tiny_lsm {
  Level_Iterator::Level_Iterator(std::shared_ptr<LSMEngine> engine,
    uint64_t max_tranc_id)
: engine_(engine), max_tranc_id_(max_tranc_id), rlock_(engine_->ssts_mtx) {
// TODO: Lab 4.6 Level_Iterator 初始化

//获取memtable迭代器
std::shared_ptr<HeapIterator> mem_iter_ptr = std::make_shared<HeapIterator>(engine_->memtable.begin(max_tranc_id));
iter_vec.push_back(mem_iter_ptr);

//获取Level0迭代器
//!这里L0层的item_vec可能是空的，level_sst_ids[0]和item_vec并没有做检查，后面get_min_key_idx()中要跳过无效的迭代器
std::vector<SearchItem> item_vec;
for(auto& sst_id : engine_->level_sst_ids[0]){
  auto sst = engine_->ssts[sst_id];
  
  for(auto iter = sst->begin(max_tranc_id);iter!=sst->end();++iter){
    if(max_tranc_id != 0 && iter.get_tranc_id()>max_tranc_id){
      // 如果开启了事务, 比当前事务 id 更大的记录是不可见的
      continue;
    }
    item_vec.emplace_back(iter.key(),iter.value(),iter.get_tranc_id(),-sst_id,0);
  }
}

std::shared_ptr<HeapIterator> l0_sst_iter = std::make_shared<HeapIterator>(item_vec,max_tranc_id);
iter_vec.push_back((l0_sst_iter));

for(auto& [level,sst_id_list] : engine_->level_sst_ids){
  if(level==0){
    continue;
  }
  std::vector<std::shared_ptr<SST>> ssts;
  for(auto sst_id : sst_id_list){
    auto sst = engine_->ssts[sst_id];
    ssts.push_back(sst);
  }
  std::shared_ptr<ConcactIterator> level_iter = std::make_shared<ConcactIterator>(ssts,max_tranc_id);
  iter_vec.push_back(level_iter);
}

while(!is_end()){
  auto min_key = get_min_key_idx();
  cur_idx_ = min_key.first;
  update_current();
  auto  cached_kv = *cached_value;
  if(cached_kv.second.size()==0){
      // 如果当前值为空, 说明当前key已经被删除了
      // 需要跳过这个key
      skip_key(cached_value->first);
      continue;
  }else{
    break;
  }
}
}

std::pair<size_t, std::string> Level_Iterator::get_min_key_idx() const {
  // TODO: Lab 4.6 获取当前 key 最小的迭代器在 iter_vec 中的索引和具体的 key
  // 先跳过和当前 key 相同的部分
  size_t min_idx = 0;
  std::string min_key = "";
  for(size_t i = 0;i<iter_vec.size();i++){
    if (!iter_vec[i]->is_valid()) {
      // 如果当前迭代器无效, 则跳过
      continue;
    }
    if(min_key==""){
      min_key = (**iter_vec[i]).first;
      min_idx = i;
    }else if((**iter_vec[i]).first<(**iter_vec[min_idx]).first){
      //替换更小的key
      min_key = (**iter_vec[i]).first;
      min_idx = i;
    }else if((**iter_vec[i]).first==(**iter_vec[min_idx]).first){
      if (max_tranc_id_!=0){
        // key相同时, 事务id大的排前面
        if((*iter_vec[i]).get_tranc_id()>((*iter_vec[min_idx]).get_tranc_id())){
          min_idx = i;
        }
      }
    }
  }
  return std::make_pair(min_idx, min_key);
}

void Level_Iterator::skip_key(const std::string &key) {
  // TODO: Lab 4.6 跳过 key 相同的部分(即被当前激活的迭代器覆盖的写入记录)
  for(size_t i = 0;i<iter_vec.size();++i){
    while((*iter_vec[i]).is_valid()&&(**(iter_vec[i])).first==key){
      ++(*iter_vec[i]);
    }
  }

}

void Level_Iterator::update_current() const {
  // TODO: Lab 4.6 更新当前值 cached_value
  if (!(*iter_vec[cur_idx_]).is_valid()) {
    throw std::runtime_error("Level_Iterator is invalid");
  }
  // Ensure cached_value points to the correct value_type
  //获取当前iter
  auto cur_kv = *(*iter_vec[cur_idx_]);
  cached_value = std::make_optional<value_type>(cur_kv.first, cur_kv.second);
  // ? 实现 -> 时你也许会用到 cached_value
}

BaseIterator &Level_Iterator::operator++() {
  // TODO: Lab 4.6 ++ 重载
  skip_key(cached_value->first);
  while(!is_end()){
    auto min_key = get_min_key_idx();
    cur_idx_ = min_key.first;
    update_current();
    auto  cached_kv = *cached_value;
    if(cached_kv.second.size()==0){
        // 如果当前值为空, 说明当前key已经被删除了
        // 需要跳过这个key
        skip_key(cached_value->first);
        continue;
    }else{
      break;
    }
  }
  return *this;
}

bool Level_Iterator::operator==(const BaseIterator &other) const {
  // TODO: Lab 4.6 == 重载
  if(other.get_type() != IteratorType::LevelIterator){
    return false;
  }
  if(this->is_valid()&&other.is_valid()){
    return (*other).first==(*this)->first&&(*other).second==(*this)->second;
  }
  if (!other.is_valid() && !is_valid()) {
    return true;
  }
  return false;
}

bool Level_Iterator::operator!=(const BaseIterator &other) const {
  // TODO: Lab 4.6 != 重载
  return !(*this==other);
}

BaseIterator::value_type Level_Iterator::operator*() const {
  // TODO: Lab 4.6 * 重载
  return *cached_value;
}

BaseIterator::pointer Level_Iterator::operator->() const {
  // TODO: Lab 4.6 -> 重载
  return &(*cached_value);
}

IteratorType Level_Iterator::get_type() const {
  return IteratorType::LevelIterator;
}

uint64_t Level_Iterator::get_tranc_id() const { return max_tranc_id_; }

bool Level_Iterator::is_end() const {
  for (auto &iter : iter_vec) {
    if ((*iter).is_valid()) {
      return false;
    }
  }
  return true;
}

bool Level_Iterator::is_valid() const { return !is_end(); }

} // namespace tiny_lsm