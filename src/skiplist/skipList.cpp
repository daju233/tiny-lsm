#include "../../include/skiplist/skiplist.h"
#include <cstdint>
#include <iostream>
#include <memory>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace tiny_lsm {

// ************************ SkipListIterator ************************
BaseIterator &SkipListIterator::operator++() {
  // TODO: Lab1.2 任务：实现SkipListIterator的++操作符
  if (this->current != nullptr){
  this->current = this->current->forward_[0];
  }
  return *this;
}

bool SkipListIterator::operator==(const BaseIterator &other) const {
  // TODO: Lab1.2 任务：实现SkipListIterator的==操作符
  
  //! DA-JU:迭代器相等（==）的含义是它们是否指向容器中的同一个位置，而不是它们指向位置上的值是否相等
  if (this->get_type() != other.get_type()) {
    return false;
  }
  //? 为什么要用dynamic_cast转换？为什么模板是const SkipListIterator &？
  auto other_it = dynamic_cast<const SkipListIterator &>(other);
  return this->current == other_it.current;
}

bool SkipListIterator::operator!=(const BaseIterator &other) const {
  // TODO: Lab1.2 任务：实现SkipListIterator的!=操作符
  return !(*this==other);
}

SkipListIterator::value_type SkipListIterator::operator*() const {
  // TODO: Lab1.2 任务：实现SkipListIterator的*操作符
  if(this->current==nullptr){
    throw std::runtime_error("对nullptr解引用");
  }
  return {this->get_key(), this->get_value()};
}

IteratorType SkipListIterator::get_type() const {
  // TODO: Lab1.2 任务：实现SkipListIterator的get_type
  // ? 主要是为了熟悉基类的定义和继承关系

  return IteratorType::SkipListIterator;
}

bool SkipListIterator::is_valid() const {
  return current && !current->key_.empty();
}
bool SkipListIterator::is_end() const { return current == nullptr; }

std::string SkipListIterator::get_key() const { return current->key_; }
std::string SkipListIterator::get_value() const { return current->value_; }
uint64_t SkipListIterator::get_tranc_id() const { return current->tranc_id_; }

// ************************ SkipList ************************
// 构造函数
SkipList::SkipList(int max_lvl) : max_level(max_lvl), current_level(1) {
  head = std::make_shared<SkipListNode>("", "", max_level, 0);
  dis_01 = std::uniform_int_distribution<>(0, 1);
  dis_level = std::uniform_int_distribution<>(0, (1 << max_lvl) - 1);
  gen = std::mt19937(std::random_device()());
}

int SkipList::random_level() {
  // ? 通过"抛硬币"的方式随机生成层数：
  // ? - 每次有50%的概率增加一层
  // ? - 确保层数分布为：第1层100%，第2层50%，第3层25%，以此类推
  // ? - 层数范围限制在[1, max_level]之间，避免浪费内存
  // TODO: Lab1.1 任务：插入时随机为这一次操作确定其最高连接的链表层数

  int lvl = 1;
  while(dis_01(gen)==1&&lvl<max_level){
    lvl++;
  }

  return lvl;
}

// 插入或更新键值对
void SkipList::put(const std::string &key, const std::string &value,
                   uint64_t tranc_id) {
  spdlog::trace("SkipList--put({}, {}, {})", key, value, tranc_id);

  // TODO: Lab1.1  任务：实现插入或更新键值对
  // ? Hint: 你需要保证不同`Level`的步长从底层到高层逐渐增加
  // ? 你可能需要使用到`random_level`函数以确定层数, 其注释中为你提供一种思路
  // ? tranc_id 为事务id, 现在你不需要关注它, 直接将其传递到 SkipListNode 的构造函数中即可

  //FIXME //!跳表有不平衡问题

  std::vector<std::shared_ptr<SkipListNode>> update(current_level);
  auto current = head; //获取跳表头节点
  
  for(int i=current_level-1;i>=0;i--){
    while(current->forward_[i]&&current->forward_[i]->key_<key){
      current = current->forward_[i];
    }
    update[i] = current;
  }  
  current = current->forward_[0]; //key在0层索引的位置

  if(current != nullptr && current->key_==key){
    size_bytes += value.size() - current->value_.size();
    current->value_ = value;
    spdlog::trace("SKipList--update({},{},{})", key, value, tranc_id);
    return;
  }
  
  int node_level = random_level();
  // auto node = std::make_shared<SkipListNode>(SkipListNode(key,value,node_level,tranc_id));
  auto node = std::make_shared<SkipListNode>(key,value,node_level,tranc_id);//就地构造
  size_bytes += value.size() + key.size() + sizeof(uint64_t);

  if (node_level>current_level){
    for (int i = current_level; i<node_level; i++) {
      update.push_back(head);
    }
    current_level = node_level;
  }

  for(int i = 0;i<node_level;i++){
      node->forward_[i] = update[i]->forward_[i];
      node->backward_[i] = update[i];
      update[i]->forward_[i] = node;
  }
}

// 查找键值对
SkipListIterator SkipList::get(const std::string &key, uint64_t tranc_id) {
  // spdlog::trace("SkipList--get({}) called", key);
  // ? 你可以参照上面的注释完成日志输出以便于调试
  // ? 日志为输出到你执行二进制所在目录下的log文件夹

  // TODO: Lab1.1 任务：实现查找键值对,
  // TODO: 并且你后续需要额外实现SkipListIterator中的TODO部分(Lab1.2)
  spdlog::trace("SkipList--get({}) called", key);

  auto current =  head;

  for(int i=current_level-1;i>=0;i--){
    while(current->forward_[i]&&current->forward_[i]->key_<key){
      current = current->forward_[i];
    }
    if(current->forward_[i] != nullptr && current->forward_[i]->key_==key){
      return SkipListIterator(current->forward_[i]);
    }
  }  
  return SkipListIterator{};
}

// 删除键值对
// ! 这里的 remove 是跳表本身真实的 remove,  lsm 应该使用 put 空值表示删除,
// ! 这里只是为了实现完整的 SkipList 不会真正被上层调用
void SkipList::remove(const std::string &key) {
  SPDLOG_DEBUG("我草");
  // TODO: Lab1.1 任务：实现删除键值对
  auto current = head;
  
  auto update = std::vector<std::shared_ptr<SkipListNode>>(max_level,head);
  for(int i=current_level-1;i>=0;i--){
    while(current->forward_[i]&&current->forward_[i]->key_<key){
      current = current->forward_[i];
    }
    update[i] = current;
  }

  auto curr = update[0]->forward_[0];
  if (curr&&curr->key_ == key){
    size_bytes-=key.size()+curr->value_.size()+sizeof(uint64_t);
    for(int i=0;i<current_level;i++){
      if (update[i]->forward_[i] != curr) {
        break;
      }
      if(curr->forward_[i]){
        curr->forward_[i]->backward_[i] = update[i];
      }
      update[i]->forward_[i]=curr->forward_[i];
    }
  }
  for(int i = 0;i<current_level;i++){
    if(!head->forward_[i]){
      current_level--; //去掉多余的层级
    }
  }
}

// 刷盘时可以直接遍历最底层链表
std::vector<std::tuple<std::string, std::string, uint64_t>> SkipList::flush() {
  // std::shared_lock<std::shared_mutex> slock(rw_mutex);
  spdlog::debug("SkipList--flush(): Starting to flush skiplist data");

  std::vector<std::tuple<std::string, std::string, uint64_t>> data;
  auto node = head->forward_[0];
  while (node) {
    data.emplace_back(node->key_, node->value_, node->tranc_id_);
    node = node->forward_[0];
  }

  spdlog::debug("SkipList--flush(): Flushed {} entries", data.size());

  return data;
}

size_t SkipList::get_size() {
  // std::shared_lock<std::shared_mutex> slock(rw_mutex);
  // auto curr = head->forward_[0];
  // while(curr){
  //   size_bytes += curr->key_.length()+curr->value_.length()+sizeof(uint64_t);
  //   curr = curr->forward_[0];
  // }
  return size_bytes;
}

// 清空跳表，释放内存
void SkipList::clear() {
  // std::unique_lock<std::shared_mutex> lock(rw_mutex);
  head = std::make_shared<SkipListNode>("", "", max_level, 0);
  size_bytes = 0;
}

SkipListIterator SkipList::begin() {
  // return SkipListIterator(head->forward[0], rw_mutex);
  return SkipListIterator(head->forward_[0]);
}

SkipListIterator SkipList::end() {
  return SkipListIterator(); // 使用空构造函数
}

// 找到前缀的起始位置
// 返回第一个前缀匹配或者大于前缀的迭代器
SkipListIterator SkipList::begin_preffix(const std::string &preffix) {
  // TODO: Lab1.3 任务：实现前缀查询的起始位置
  auto curr = head;
  for(int i = current_level-1;i>=0;--i){
    while(curr->forward_[i]&&curr->forward_[i]->key_ < preffix) {
     curr = curr->forward_[i];
    }
  }
  // this->print_skiplist();
  return SkipListIterator{curr->forward_[0]};
}

// 找到前缀的终结位置
SkipListIterator SkipList::end_preffix(const std::string &prefix) {
  // TODO: Lab1.3 任务：实现前缀查询的终结位置
  std::string key = prefix;
  auto curr = head;
  for(int i=key.length()-1;i>=0;--i){
    if(static_cast<unsigned char>(key[i])<255){
      ++key[i];
      break;
    }
  }//第一个比前缀大的
  for(int i = current_level-1;i>=0;--i){
    while(curr->forward_[i]&&curr->forward_[i]->key_ < key) {
     curr = curr->forward_[i];
    }
  }//搜索到curr的后一个>=这个更大的前缀，也就是这个前缀的前一个
  return SkipListIterator{curr->forward_[0]};
}
//!为什么美人是对的？
// ? 这里单调谓词的含义是, 整个数据库只会有一段连续区间满足此谓词
// ? 例如之前特化的前缀查询，以及后续可能的范围查询，都可以转化为谓词查询
// ? 返回第一个满足谓词的位置和最后一个满足谓词的迭代器
// ? 如果不存在, 范围nullptr
// ? 谓词作用于key, 且保证满足谓词的结果只在一段连续的区间内, 例如前缀匹配的谓词
// ? predicate返回值:
// ?   0: 满足谓词
// ?   >0: 不满足谓词, 需要向右移动
// ?   <0: 不满足谓词, 需要向左移动
// ! Skiplist 中的谓词查询不会进行事务id的判断, 需要上层自己进行判断
std::optional<std::pair<SkipListIterator, SkipListIterator>>
SkipList::iters_monotony_predicate(
    std::function<int(const std::string &)> predicate) {
  // TODO: Lab1.3 任务：实现谓词查询的起始位置
  auto curr = head;
  for(int i = current_level-1;i>=0;--i){
    //找到第一个符合谓词的地方
    while(curr->forward_[i]&&predicate(curr->key_)>0){
      curr=curr->forward_[i];
    }
    if(predicate(curr->key_)<0&&curr->backward_[i].lock()!=nullptr){
      curr = curr->backward_[i].lock();
      continue;
    }
    if(predicate(curr->key_)==0){
      break;
    }
  }
  if (predicate(curr->key_)!=0){
    return std::nullopt;
  }
  auto res = std::pair<SkipListIterator, SkipListIterator>();
  auto left = curr;
  auto right = curr;
  while(left->backward_[0].lock()!=nullptr&&predicate(left->backward_[0].lock()->key_)==0){
    //? lock 可以获取一个weak_ptr的临时shared_ptr对象
    left = left->backward_[0].lock();
  }
  while(right->forward_[0]&&predicate(right->forward_[0]->key_)==0){
    right = right->forward_[0];
  }
  right = right->forward_[0];//开区间
  res.first = SkipListIterator(left);
  res.second = SkipListIterator(right);
  return res;
}

// ? 打印跳表, 你可以在出错时调用此函数进行调试
void SkipList::print_skiplist() {
  for (int level = 0; level < current_level; level++) {
    std::cout << "Level " << level << ": ";
    auto current = head->forward_[level];
    while (current) {
      std::cout << current->key_;
      current = current->forward_[level];
      if (current) {
        std::cout << " -> ";
      }
    }
    std::cout << std::endl;
  }
  std::cout << std::endl;
}
} // namespace tiny_lsm