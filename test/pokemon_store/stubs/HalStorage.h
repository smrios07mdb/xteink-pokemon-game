#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

using oflag_t = uint8_t;
constexpr oflag_t O_RDONLY = 0;
constexpr oflag_t O_WRONLY = 1U << 0U;
constexpr oflag_t O_RDWR = 1U << 1U;
constexpr oflag_t O_CREAT = 1U << 2U;
constexpr oflag_t O_TRUNC = 1U << 3U;

class HalStorage;

class HalFile {
 public:
  HalFile() = default;
  ~HalFile() { close(); }
  HalFile(HalFile&& other) noexcept { moveFrom(other); }
  HalFile& operator=(HalFile&& other) noexcept {
    if (this != &other) {
      close();
      moveFrom(other);
    }
    return *this;
  }
  HalFile(const HalFile&) = delete;
  HalFile& operator=(const HalFile&) = delete;

  uint64_t fileSize64() const;
  bool seek(size_t position);
  int read(void* output, size_t count);
  size_t write(const void* input, size_t count);
  bool sync();
  bool close();
  bool isOpen() const { return open_; }
  explicit operator bool() const { return open_; }
  bool isDirectory() const { return open_ && directory_; }
  size_t getName(char* name, size_t size) const;
  HalFile openNextFile();
  bool allocationFailed() const { return false; }
  bool iterationFailed() const { return iterationFailed_; }

 private:
  friend class HalStorage;
  HalFile(HalStorage* owner, std::string path, std::vector<uint8_t>* bytes, bool writable)
      : owner_(owner), path_(std::move(path)), bytes_(bytes), writable_(writable), open_(true) {}
  void moveFrom(HalFile& other) noexcept {
    owner_ = other.owner_;
    path_ = std::move(other.path_);
    bytes_ = other.bytes_;
    position_ = other.position_;
    writable_ = other.writable_;
    open_ = other.open_;
    directory_ = other.directory_;
    iterationFailed_ = other.iterationFailed_;
    children_ = std::move(other.children_);
    nextChild_ = other.nextChild_;
    other.owner_ = nullptr;
    other.bytes_ = nullptr;
    other.position_ = 0;
    other.writable_ = false;
    other.open_ = false;
  }

  HalStorage* owner_ = nullptr;
  std::string path_{};
  std::vector<uint8_t>* bytes_ = nullptr;
  size_t position_ = 0;
  bool writable_ = false;
  bool open_ = false;
  bool directory_ = false;
  bool iterationFailed_ = false;
  std::vector<std::string> children_{};  // full paths, when this is a folder
  size_t nextChild_ = 0;
};

using FsFile = HalFile;

class HalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage instance;
    return instance;
  }

  void clear() {
    files_.clear();
    openCounts_.clear();
    directories_.clear();
    writtenPaths_.clear();
    failDirectoryListing_.clear();
    failMakeDirectory_ = false;
    unreadableName_.clear();
    unreadableFile_.clear();
    removeDirLimit_ = SIZE_MAX;
    writeLimit_ = SIZE_MAX;
    writtenBytes_ = 0;
    failSync_ = false;
    failWritableOpen_ = false;
    failRemove_ = false;
    failRename_ = false;
    failRenameFrom_.clear();
    powerCutRenameFrom_.clear();
    failRead_ = false;
    failOpenPath_.clear();
    failOpenCount_ = 0;
    failOpenSkip_ = 0;
    corruptNextWritePath_.clear();
    corruptNextWriteOffset_ = 0;
  }

  void setWriteLimit(const size_t limit) {
    writeLimit_ = limit;
    writtenBytes_ = 0;
  }
  void clearWriteLimit() {
    writeLimit_ = SIZE_MAX;
    writtenBytes_ = 0;
  }
  void setFailSync(const bool fail) { failSync_ = fail; }
  void setFailWritableOpen(const bool fail) { failWritableOpen_ = fail; }
  void setFailRemove(const bool fail) { failRemove_ = fail; }
  void setFailRename(const bool fail) { failRename_ = fail; }
  void setFailRead(const bool fail) { failRead_ = fail; }
  // rename() of this one path fails.
  void setFailRenameFrom(const char* path) { failRenameFrom_ = path; }
  // The power goes just before this path is renamed: rename() throws PowerCut.
  struct PowerCut {};
  void setPowerCutOnRenameFrom(const char* path) { powerCutRenameFrom_ = path; }
  // The next `count` read-only opens of `path` fail, then it opens normally
  // again: a card hiccup, with the file itself intact. The first `skip` of them
  // still work.
  void setFailNextOpens(const char* path, const size_t count, const size_t skip = 0) {
    failOpenPath_ = path;
    failOpenCount_ = count;
    failOpenSkip_ = skip;
  }
  // Some of the opens armed above have not happened yet.
  bool failOpensPending() const { return failOpenCount_ != 0; }
  void setByte(const char* path, const size_t offset, const uint8_t value) {
    auto found = files_.find(path);
    if (found != files_.end() && offset < found->second.size()) found->second[offset] = value;
  }
  // Arms a one-shot corruption: the NEXT write() to `path` that actually
  // covers `offset` flips that byte in the underlying buffer right as it's
  // written (simulating real storage-medium bit rot during/just after a
  // write), then disarms itself. Lets a test exercise a store's write-verify
  // step (a read-back that must still catch a bad write) without needing a
  // hook into the middle of that write function itself.
  void setCorruptNextWrite(const char* path, const size_t offset) {
    corruptNextWritePath_ = path;
    corruptNextWriteOffset_ = offset;
  }

  void setFailMakeDirectory(const bool fail) { failMakeDirectory_ = fail; }
  // Listing this folder stops with a read error after its first entry.
  void setFailDirectoryListing(const char* path) { failDirectoryListing_ = path; }
  // getName() fails for this entry.
  void setUnreadableName(const char* path) { unreadableName_ = path; }
  // read() fails for this file.
  void setUnreadableFile(const char* path) { unreadableFile_ = path; }
  // removeDir() stops with an error after deleting this many files.
  void setRemoveDirLimit(const size_t files) { removeDirLimit_ = files; }
  const std::map<std::string, std::vector<uint8_t>>& files() const { return files_; }
  // Every path opened for writing, removed or renamed since clear() or forgetWrittenPaths().
  const std::set<std::string>& writtenPaths() const { return writtenPaths_; }
  void forgetWrittenPaths() { writtenPaths_.clear(); }

  // Folders exist once made here, or while a file is inside them.
  bool ensureDirectoryExists(const char* path) {
    if (failMakeDirectory_ || files_.find(path) != files_.end()) return false;
    directories_.insert(path);
    return true;
  }
  bool isDirectory(const std::string& path) const {
    const std::string prefix = path + "/";
    const auto file = files_.lower_bound(prefix);
    return directories_.count(path) != 0 ||
           (file != files_.end() && file->first.compare(0, prefix.size(), prefix) == 0);
  }
  bool removeDir(const char* path) {
    if (failRemove_ || !isDirectory(path)) return false;
    const std::string prefix = std::string(path) + "/";
    size_t removed = 0;
    bool stopped = false;
    std::erase_if(files_, [&](const auto& file) {
      if (file.first.compare(0, prefix.size(), prefix) != 0) return false;
      stopped = stopped || removed == removeDirLimit_;
      if (stopped) return false;
      ++removed;
      writtenPaths_.insert(file.first);
      return true;
    });
    if (stopped) return false;
    std::erase_if(directories_, [&](const std::string& directory) {
      return directory == path || directory.compare(0, prefix.size(), prefix) == 0;
    });
    writtenPaths_.insert(path);
    return true;
  }
  bool exists(const char* path) const { return files_.find(path) != files_.end() || isDirectory(path); }
  bool remove(const char* path) {
    writtenPaths_.insert(path);
    return !failRemove_ && files_.erase(path) != 0;
  }
  bool rename(const char* oldPath, const char* newPath) {
    if (!powerCutRenameFrom_.empty() && powerCutRenameFrom_ == oldPath) throw PowerCut{};
    if (failRename_ || failRenameFrom_ == oldPath || exists(newPath)) return false;
    writtenPaths_.insert(oldPath);
    writtenPaths_.insert(newPath);
    if (isDirectory(oldPath)) return renameDirectory(oldPath, newPath);
    auto found = files_.find(oldPath);
    if (found == files_.end() || openCounts_[oldPath] != 0) return false;
    files_.emplace(newPath, std::move(found->second));
    files_.erase(found);
    return true;
  }

  HalFile open(const char* path, const oflag_t flags = O_RDONLY) {
    const std::string key(path);
    if (openCounts_[key] != 0) return {};
    const bool writable = (flags & (O_WRONLY | O_RDWR)) != 0;
    if (writable && failWritableOpen_) return {};
    if (!writable && failOpenCount_ != 0 && failOpenPath_ == key) {
      if (failOpenSkip_ == 0) {
        --failOpenCount_;
        return {};
      }
      --failOpenSkip_;
    }
    auto found = files_.find(key);
    if (found == files_.end()) {
      if (isDirectory(key)) return writable ? HalFile() : openDirectory(key);
      if ((flags & O_CREAT) == 0) return {};
      found = files_.try_emplace(key).first;
    }
    if (writable) writtenPaths_.insert(key);
    if ((flags & O_TRUNC) != 0) found->second.clear();
    ++openCounts_[key];
    return HalFile(this, key, &found->second, writable);
  }

  size_t writableBytes(const size_t requested) {
    if (writtenBytes_ >= writeLimit_) return 0;
    const size_t allowed = std::min(requested, writeLimit_ - writtenBytes_);
    writtenBytes_ += allowed;
    return allowed;
  }
  bool syncAllowed() const { return !failSync_; }
  bool readAllowed(const std::string& path) const { return !failRead_ && unreadableFile_ != path; }

  void fileClosed(const std::string& path) {
    auto found = openCounts_.find(path);
    if (found != openCounts_.end() && found->second != 0) --found->second;
  }

 private:
  bool renameDirectory(const std::string& from, const std::string& to) {
    const std::string prefix = from + "/";
    std::map<std::string, std::vector<uint8_t>> moved;
    for (auto file = files_.begin(); file != files_.end();) {
      if (file->first.compare(0, prefix.size(), prefix) != 0) {
        ++file;
        continue;
      }
      moved.emplace(to + "/" + file->first.substr(prefix.size()), std::move(file->second));
      file = files_.erase(file);
    }
    files_.merge(moved);
    directories_.erase(from);
    directories_.insert(to);
    return true;
  }
  HalFile openDirectory(const std::string& path) {
    const std::string prefix = path + "/";
    std::set<std::string> children;
    const auto add = [&](const std::string& entry) {
      if (entry.compare(0, prefix.size(), prefix) == 0)
        children.insert(entry.substr(0, entry.find('/', prefix.size())));
    };
    for (const auto& file : files_) add(file.first);
    for (const std::string& directory : directories_) add(directory);
    ++openCounts_[path];
    HalFile opened(this, path, nullptr, false);
    opened.directory_ = true;
    opened.children_.assign(children.begin(), children.end());
    return opened;
  }

  std::map<std::string, std::vector<uint8_t>> files_{};
  std::set<std::string> directories_{};
  std::set<std::string> writtenPaths_{};
  std::string failDirectoryListing_{};
  bool failMakeDirectory_ = false;
  std::string unreadableName_{};
  std::string unreadableFile_{};
  size_t removeDirLimit_ = SIZE_MAX;
  std::map<std::string, size_t> openCounts_{};
  size_t writeLimit_ = SIZE_MAX;
  size_t writtenBytes_ = 0;
  bool failSync_ = false;
  bool failWritableOpen_ = false;
  bool failRemove_ = false;
  bool failRename_ = false;
  bool failRead_ = false;
  std::string failRenameFrom_{};
  std::string powerCutRenameFrom_{};
  std::string failOpenPath_{};
  size_t failOpenCount_ = 0;
  size_t failOpenSkip_ = 0;
  std::string corruptNextWritePath_{};
  size_t corruptNextWriteOffset_ = 0;

 public:
  bool nameUnreadable(const std::string& path) const { return unreadableName_ == path; }
  bool listingFails(const std::string& path) const { return failDirectoryListing_ == path; }
  // Called by HalFile::write() below - not part of the test-facing API.
  void maybeCorruptWrite(const std::string& path, std::vector<uint8_t>& bytes, const size_t writeStart,
                         const size_t writeLen) {
    if (corruptNextWritePath_.empty() || corruptNextWritePath_ != path) return;
    if (corruptNextWriteOffset_ < writeStart || corruptNextWriteOffset_ >= writeStart + writeLen) return;
    if (corruptNextWriteOffset_ >= bytes.size()) return;
    bytes[corruptNextWriteOffset_] ^= 0xFFU;
    corruptNextWritePath_.clear();
  }
};

#define Storage HalStorage::getInstance()

inline uint64_t HalFile::fileSize64() const { return open_ && bytes_ != nullptr ? bytes_->size() : 0; }

// 0, like SdFat, when the name does not fit.
inline size_t HalFile::getName(char* name, const size_t size) const {
  const std::string base = path_.substr(path_.rfind('/') + 1);
  if (!open_ || base.size() + 1 > size || owner_->nameUnreadable(path_)) return 0;
  std::memcpy(name, base.c_str(), base.size() + 1);
  return base.size();
}

inline HalFile HalFile::openNextFile() {
  if (!isDirectory() || nextChild_ >= children_.size()) return {};
  if (nextChild_ == 1 && owner_->listingFails(path_)) {
    iterationFailed_ = true;
    return {};
  }
  return owner_->open(children_[nextChild_++].c_str());
}

inline bool HalFile::seek(const size_t position) {
  if (!open_ || position > bytes_->size()) return false;
  position_ = position;
  return true;
}

inline int HalFile::read(void* output, const size_t count) {
  if (!open_ || !owner_->readAllowed(path_) || position_ > bytes_->size()) return -1;
  const size_t available = bytes_->size() - position_;
  const size_t copied = std::min(count, available);
  if (copied != 0) std::memcpy(output, bytes_->data() + position_, copied);
  position_ += copied;
  return static_cast<int>(copied);
}

inline size_t HalFile::write(const void* input, const size_t count) {
  if (!open_ || !writable_) return 0;
  const size_t allowed = owner_->writableBytes(count);
  if (position_ + allowed > bytes_->size()) bytes_->resize(position_ + allowed);
  if (allowed != 0) std::memcpy(bytes_->data() + position_, input, allowed);
  if (allowed != 0) owner_->maybeCorruptWrite(path_, *bytes_, position_, allowed);
  position_ += allowed;
  return allowed;
}

inline bool HalFile::sync() { return open_ && owner_->syncAllowed(); }

inline bool HalFile::close() {
  if (!open_) return true;
  owner_->fileClosed(path_);
  owner_ = nullptr;
  bytes_ = nullptr;
  position_ = 0;
  writable_ = false;
  open_ = false;
  return true;
}
