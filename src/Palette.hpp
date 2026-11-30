#pragma once

#include "ColorMath.hpp"
#include <charconv>
#include <string>
#include <string_view>
#include <vector>

namespace picker::palette {
enum class Source : unsigned { Unknown,Game,Windows };
enum class View { Recent,Pinned,Favorites };
enum class Flag : unsigned { Pin=1,Favorite=2 };
struct Entry {
    RGB color;
    Source source;
    unsigned flags=0;
    bool has(Flag flag) const { return flags&static_cast<unsigned>(flag); }
};

class Catalog {
    static constexpr std::size_t recentLimit=120;
    static constexpr std::size_t storedLimit=120;
    std::vector<Entry> m_entries;

    auto find(RGB color) {
        return std::find_if(m_entries.begin(),m_entries.end(),[color](auto const& entry) { return entry.color==color; });
    }
    void prune() {
        std::size_t recent=0,saved=0;
        std::erase_if(m_entries,[&](Entry const& entry) {
            return entry.flags ? ++saved>storedLimit : ++recent>recentLimit;
        });
    }
    static bool number(std::string_view input,unsigned& value) {
        if (input.empty()) return false;
        auto r=std::from_chars(input.data(),input.data()+input.size(),value);
        return r.ec==std::errc{} && r.ptr==input.data()+input.size();
    }
public:
    Entry const* get(RGB color) const {
        auto it=std::find_if(m_entries.begin(),m_entries.end(),[color](auto const& entry) { return entry.color==color; });
        return it==m_entries.end() ? nullptr : &*it;
    }
    void record(RGB color,Source source) {
        auto it=find(color);
        Entry entry{color,source};
        if (it!=m_entries.end()) {
            entry.flags=it->flags;
            if (source==Source::Unknown) entry.source=it->source;
            m_entries.erase(it);
        }
        m_entries.insert(m_entries.begin(),entry);
        prune();
    }
    bool toggle(RGB color,Flag flag) {
        auto it=find(color);
        if (it==m_entries.end()) { record(color,Source::Unknown); it=m_entries.begin(); }
        if (!it->flags && static_cast<std::size_t>(std::count_if(m_entries.begin(),m_entries.end(),
            [](Entry const& a){return a.flags!=0;}))>=storedLimit)
            return false;
        it->flags^=static_cast<unsigned>(flag);
        prune();
        return true;
    }
    std::vector<Entry> entries(View filter) const {
        if (filter==View::Recent) return m_entries;
        std::vector<Entry> out;
        auto flag=filter==View::Pinned ? Flag::Pin : Flag::Favorite;
        for (auto const& item:m_entries) if (item.has(flag)) out.push_back(item);
        return out;
    }
    std::string save() const {
        std::string data;
        for (auto const& item:m_entries) {
            data+=std::to_string(item.color.packed())+':'+std::to_string(static_cast<unsigned>(item.source))+':'+std::to_string(item.flags)+';';
        }
        return data;
    }
    static Catalog load(std::string_view data) {
        Catalog result;
        for (unsigned read=0;read<storedLimit+recentLimit && !data.empty();++read) {
            auto split=data.find(';');
            auto item=data.substr(0,split);
            if (split==data.npos) data={}; else data.remove_prefix(split+1);
            auto a=item.find(':');
            if (a==item.npos) continue;
            auto b=item.find(':',a+1);
            if (b==item.npos) continue;
            unsigned rgb=0,source=0,flags=0;
            if (!number(item.substr(0,a),rgb) || !number(item.substr(a+1,b-a-1),source) ||
                !number(item.substr(b+1),flags) || rgb>0xFFFFFF || source>2 || flags>3) continue;
            auto color=RGB::fromPacked(rgb);
            if (!result.get(color)) result.m_entries.push_back({color,static_cast<Source>(source),flags});
        }
        result.prune();
        return result;
    }
};
}
