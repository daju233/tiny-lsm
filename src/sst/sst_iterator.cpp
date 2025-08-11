#include "../../include/sst/sst_iterator.h"
#include "../../include/sst/sst.h"
#include <cstddef>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace tiny_lsm {

// predicate返回值:
//   0: 谓词
//   >0: 不满足谓词, 需要向右移动
//   <0: 不满足谓词, 需要向左移动
std::optional<std::pair<SstIterator, SstIterator>> sst_iters_monotony_predicate(
    std::shared_ptr<SST> sst, uint64_t tranc_id,
    std::function<int(const std::string &)> predicate) {
  // TODO: Lab 3.7 实现谓词查询功能
  std::optional<SstIterator> final_begin = std::nullopt;
  std::optional<SstIterator> final_end = std::nullopt;
  for(int i = 0;i< sst->num_blocks();i++){
    auto block = sst->read_block(i);

    BlockMeta &meta_i = sst->meta_entries[i];
    if (predicate(meta_i.first_key) < 0 ) {
      break;
    }
    if (predicate(meta_i.last_key) > 0){
      continue;
    }

    auto res = block->get_monotony_predicate_iters(tranc_id, predicate);
    if(res.has_value()){
      if(!final_begin.has_value()){
        final_begin = SstIterator{sst,tranc_id};
        final_begin->set_block_idx(i);
        final_begin->set_block_it(res.value().first);
       }
       auto tmp_it = SstIterator{sst,tranc_id};
       tmp_it.set_block_idx(i);
       tmp_it.set_block_it(res.value().second);
       final_end = tmp_it;
    }
  }

  if (!final_begin.has_value() || !final_end.has_value()) {
    return std::nullopt;
  }
  
  return std::make_pair(final_begin.value(),final_end.value());
}

SstIterator::SstIterator(std::shared_ptr<SST> sst, uint64_t tranc_id)
    : m_sst(sst), m_block_idx(0), m_block_it(nullptr), max_tranc_id_(tranc_id) {
  if (m_sst) {
    seek_first();
  }
}

SstIterator::SstIterator(std::shared_ptr<SST> sst, const std::string &key,
                         uint64_t tranc_id)
    : m_sst(sst), m_block_idx(0), m_block_it(nullptr), max_tranc_id_(tranc_id) {
  if (m_sst) {
    seek(key);
  }
}

void SstIterator::set_block_idx(size_t idx) { m_block_idx = idx; }
void SstIterator::set_block_it(std::shared_ptr<BlockIterator> it) {
  m_block_it = it;
}

void SstIterator::seek_first() {
  // TODO: Lab 3.6 将迭代器定位到第一个key
  if(!m_sst || m_block_idx<=0 ){
    m_block_it = nullptr;
  }
  m_block_it = std::make_shared<BlockIterator>(m_sst->read_block(0),0,max_tranc_id_);
}

void SstIterator::seek(const std::string &key) {
  // TODO: Lab 3.6 将迭代器定位到指定key的位置
  if(!m_sst){
    m_block_it = nullptr;
    return;
  }
  try{
    if(m_block_idx == -1 || m_block_idx>=m_sst->num_blocks()){
      m_block_idx = m_sst->num_blocks();
      m_block_it = nullptr;
      return;
    }
    size_t idx = m_sst->find_block_idx(key);
    auto block = m_sst->read_block(idx);
    if(!block){
      m_block_it = nullptr;
      return;
    }
    
    m_block_it = std::make_shared<BlockIterator>(block,key,max_tranc_id_);
  
    if (m_block_it->is_end()) {
      // block 中找不到
      m_block_idx = m_sst->num_blocks();
      m_block_it = nullptr;
      return;
    }
  }
  catch(const std::exception &){
    m_block_it = nullptr;
    return;
  }
}

std::string SstIterator::key() {
  if (!m_block_it) {
    throw std::runtime_error("Iterator is invalid");
  }
  return (*m_block_it)->first;
}

std::string SstIterator::value() {
  if (!m_block_it) {
    throw std::runtime_error("Iterator is invalid");
  }
  return (*m_block_it)->second;
}
/*
BaseIterator &SstIterator::operator++() {
  // TODO: Lab 3.6 实现迭代器自增
  if(!m_block_it){
    return *this; //???为什么
  }
  auto ptr = *m_block_it;
  ++ptr;
  if(ptr.is_end()){
    m_block_idx++;
    if(m_block_idx<m_sst->num_blocks()){
      m_block_it = std::make_shared<BlockIterator>(m_sst->read_block(m_block_idx),0,max_tranc_id_);
    }else{
      m_block_it = nullptr;
    }
  }
  return *this;
}//!这种写法开销更低
*/
BaseIterator &SstIterator::operator++() {
  // TODO: Lab 3.6 实现迭代器自增
  if(!m_block_it){
    return *this; //???为什么
  }
  ++(*m_block_it);
  if(m_block_it->is_end()){
    m_block_idx++;
    if(m_block_idx<m_sst->num_blocks()){
      auto next_block = m_sst->read_block(m_block_idx);
      BlockIterator new_blk_it = BlockIterator(next_block,0,max_tranc_id_);
      (*m_block_it) = new_blk_it;
      //!直接更改shared_ptr中的blockiterator的属性
    }else{
      m_block_it = nullptr;
    }
  }
  return *this;
}

bool SstIterator::operator==(const BaseIterator &other) const {
  // TODO: Lab 3.6 实现迭代器比较
  if (other.get_type() != IteratorType::SstIterator) {
    return false;
  }
  auto other_it = dynamic_cast<const SstIterator &>(other);
  if(m_sst == other_it.m_sst&&other_it.m_block_it==m_block_it&&other_it.m_block_idx==m_block_idx&&max_tranc_id_==max_tranc_id_){
    return true;
  }
  return false;
}

bool SstIterator::operator!=(const BaseIterator &other) const {
  // TODO: Lab 3.6 实现迭代器比较
  auto other_it = dynamic_cast<const SstIterator &>(other);
  return !(other_it==*this) ;
}

SstIterator::value_type SstIterator::operator*() const {
  // TODO: Lab 3.6 实现迭代器解引用
  auto value = *(*m_block_it);
  return value;
}

IteratorType SstIterator::get_type() const { return IteratorType::SstIterator; }

uint64_t SstIterator::get_tranc_id() const { return max_tranc_id_; }
bool SstIterator::is_end() const { return !m_block_it; }

bool SstIterator::is_valid() const {
  return m_block_it && !m_block_it->is_end() &&
         m_block_idx < m_sst->num_blocks();
}
SstIterator::pointer SstIterator::operator->() const {
  update_current();
  return &(*cached_value);
}

void SstIterator::update_current() const {
  if (!cached_value && m_block_it && !m_block_it->is_end()) {
    cached_value = *(*m_block_it);
  }
}
//合并并去重l0处的sst
std::pair<HeapIterator, HeapIterator>
SstIterator::merge_sst_iterator(std::vector<SstIterator> iter_vec,
                                uint64_t tranc_id) {
  if (iter_vec.empty()) {
    return std::make_pair(HeapIterator(), HeapIterator());
  }

  HeapIterator it_begin;
  for (auto &iter : iter_vec) {
    while (iter.is_valid() && !iter.is_end()) {
      it_begin.items.emplace(
          iter.key(), iter.value(), -iter.m_sst->get_sst_id(), 0,
          tranc_id); // ! 此处的level暂时没有作用, 都作用于同一层的比较
      ++iter;
    }
  }
  return std::make_pair(it_begin, HeapIterator());
}
} // namespace tiny_lsm