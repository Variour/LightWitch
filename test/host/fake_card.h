// A card part in memory for the host tests: the calls of fs::FS and fs::File
// that the hub's file code uses. Names ignore case as on FAT.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

struct FakeNode {
    std::string name;  // as written
    bool dir = false;
    std::string data;
};

using FakeNodes = std::map<std::string, FakeNode>;

inline std::string fakeKey(const char* path) {
    std::string k = path;
    while (k.size() > 1 && k.back() == '/') k.pop_back();
    for (char& c : k)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return k == "/" ? "" : k;
}

class FakeFile {
   public:
    FakeFile() = default;
    FakeFile(FakeNodes* nodes, const std::string& path) : _nodes(nodes), _path(path) {
        const std::string key = fakeKey(path.c_str());
        _dir = key.empty() || nodes->at(key).dir;
        _key = key;
        for (auto& n : *nodes) {
            const size_t slash = n.first.rfind('/');
            if (_dir && n.first.substr(0, slash) == key)
                _children.push_back({n.second.name, n.second.dir});
        }
    }
    explicit operator bool() const { return _nodes != nullptr; }
    bool isDirectory() const { return _dir; }
    size_t size() const { return _dir ? 0 : _nodes->at(_key).data.size(); }
    size_t read(uint8_t* buf, size_t len) {
        const std::string& d = _nodes->at(_key).data;
        const size_t n = _at + len > d.size() ? d.size() - _at : len;
        memcpy(buf, d.data() + _at, n);
        _at += n;
        return n;
    }
    bool seek(uint32_t at) {
        if (at > size()) return false;
        _at = at;
        return true;
    }
    size_t write(const uint8_t* buf, size_t len) {
        if (full && *full < len) return 0;
        if (full) *full -= len;
        _nodes->at(_key).data.append((const char*)buf, len);
        return len;
    }
    std::string getNextFileName(bool* isDir) {
        if (_child >= _children.size()) return "";
        *isDir = _children[_child].second;
        return _path + "/" + _children[_child++].first;
    }
    void close() { _nodes = nullptr; }

    size_t* full = nullptr;  // the bytes left on the card, nullptr: enough

   private:
    FakeNodes* _nodes = nullptr;
    std::string _path, _key;
    bool _dir = false;
    size_t _at = 0, _child = 0;
    std::vector<std::pair<std::string, bool>> _children;
};

class FakeFs {
   public:
    FakeNodes nodes;
    bool readOnly = false;
    bool small = false;  // room bytes are left
    size_t room = 0;

    FakeFile open(const char* path, const char* mode, bool = false) {
        const std::string key = fakeKey(path);
        if (mode[0] != 'r') {
            if (readOnly || !_parent(key)) return FakeFile();
            FakeNode& n = nodes[key];
            if (n.dir) return FakeFile();
            if (mode[0] == 'w') n.data.clear();
            if (n.name.empty()) n.name = _leaf(path);
        } else if (!key.empty() && !nodes.count(key)) {
            return FakeFile();
        }
        FakeFile f(&nodes, path);
        if (small) f.full = &room;
        return f;
    }
    bool exists(const char* path) { return fakeKey(path).empty() || nodes.count(fakeKey(path)); }
    bool mkdir(const char* path) {
        const std::string key = fakeKey(path);
        if (readOnly || !_parent(key)) return false;
        if (nodes.count(key)) return nodes[key].dir;
        nodes[key] = {_leaf(path), true, ""};
        return true;
    }
    bool remove(const char* path) {
        const std::string key = fakeKey(path);
        if (readOnly || !nodes.count(key) || nodes[key].dir) return false;
        return nodes.erase(key) == 1;
    }
    bool rmdir(const char* path) {
        const std::string key = fakeKey(path);
        if (readOnly || !nodes.count(key) || !nodes[key].dir) return false;
        for (auto& n : nodes)
            if (n.first.compare(0, key.size() + 1, key + "/") == 0) return false;
        return nodes.erase(key) == 1;
    }
    bool rename(const char* from, const char* to) {
        const std::string a = fakeKey(from), b = fakeKey(to);
        if (readOnly || !nodes.count(a) || !_parent(b) || (a != b && nodes.count(b))) return false;
        FakeNodes moved;
        for (auto it = nodes.begin(); it != nodes.end();) {
            const bool in = it->first == a || it->first.compare(0, a.size() + 1, a + "/") == 0;
            if (!in) {
                ++it;
                continue;
            }
            moved[b + it->first.substr(a.size())] = it->second;
            it = nodes.erase(it);
        }
        moved[b].name = _leaf(to);
        nodes.insert(moved.begin(), moved.end());
        return true;
    }

    // ── For the tests ────────────────────────────────────────────────────────
    // Writes a file with its folders.
    void put(const char* path, const char* data) {
        std::string p = path;
        for (size_t i = 1; (i = p.find('/', i)) != std::string::npos; i++)
            mkdir(p.substr(0, i).c_str());
        auto f = open(path, "w");
        f.write((const uint8_t*)data, strlen(data));
    }
    std::string text(const char* path) {
        return nodes.count(fakeKey(path)) ? nodes[fakeKey(path)].data : "(missing)";
    }

   private:
    static std::string _leaf(const char* path) { return strrchr(path, '/') + 1; }
    bool _parent(const std::string& key) {
        const size_t slash = key.rfind('/');
        if (slash == std::string::npos) return false;
        const std::string up = key.substr(0, slash);
        return up.empty() || (nodes.count(up) && nodes[up].dir);
    }
};
