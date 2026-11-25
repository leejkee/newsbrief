#include "collection.hpp"
#include <algorithm>
#include <charconv>
#include <iomanip>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace brief::collection {
namespace {
[[noreturn]] void invalid() { throw std::runtime_error("invalid model diff"); }
std::string ref(size_t index) {
    std::ostringstream out;
    out << "[S" << std::setw(2) << std::setfill('0') << index+1 << ']';
    return out.str();
}
std::string plain(std::string text) {
    for(char& c:text) if(static_cast<unsigned char>(c)<32) c=' ';
    return text;
}
std::string markdown(const std::string& text) {
    std::string out;
    for(char c:text) {
        if(std::string_view("\\`*_{}[]<>#|~!&").find(c)!=std::string_view::npos) out+='\\';
        out+=c;
    }
    return out;
}
std::vector<std::string> apply_diff(const std::vector<std::string>& source, const std::string& patch) {
    if(patch.empty()) return source;
    std::istringstream in(patch);
    std::string line;
    if(!std::getline(in,line) || line!="--- draft.md" ||
       !std::getline(in,line) || line!="+++ draft.md") invalid();
    static const std::regex hunk(R"(@@ -([0-9]+)(?:,([0-9]+))? \+([0-9]+)(?:,([0-9]+))? @@)");
    std::vector<std::string> out;
    size_t cursor=0;
    if(!std::getline(in,line)) invalid();
    do {
        std::smatch m;
        if(!std::regex_match(line,m,hunk)) invalid();
        auto count=[&](int i)->size_t { return m[i].matched ? std::stoull(m[i]) : 1; };
        auto offset=[](size_t start,size_t length) {
            if(length && !start) invalid();
            return length ? start-1 : start;
        };
        size_t removed=count(2),added=count(4);
        size_t start=offset(count(1),removed), target=offset(count(3),added);
        if(start<cursor || start>source.size() || (!removed && !added)) invalid();
        out.insert(out.end(),source.begin()+cursor,source.begin()+start);
        cursor=start;
        if(out.size()!=target) invalid();
        while(removed || added) {
            if(!std::getline(in,line) || line.empty()) invalid();
            char op=line.front();
            std::string content=line.substr(1);
            if(op!=' ' && op!='-' && op!='+') invalid();
            if(op!='+') {
                if(!removed || cursor==source.size() || source[cursor++]!=content) invalid();
                --removed;
            }
            if(op!='-') {
                if(!added) invalid();
                out.push_back(std::move(content)); --added;
            }
        }
    } while(std::getline(in,line));
    out.insert(out.end(),source.begin()+cursor,source.end());
    return out;
}
}
std::vector<std::string> draft(const std::vector<Article>& articles) {
    std::vector<std::string> lines;
    for(const auto& a:articles) {
        auto text=plain(a.title);
        if(!a.summary.empty()) text+=" — "+plain(a.summary);
        lines.push_back("- "+ref(lines.size())+" | "+text);
    }
    return lines;
}
std::string edit(const std::vector<Article>& articles, const std::vector<std::string>& lines,
                 const std::string& diff) {
    std::string body;
    std::set<size_t> used;
    for(const auto& line:apply_diff(lines,diff)) {
        std::string_view rest(line);
        if(!rest.starts_with("- ")) invalid();
        rest.remove_prefix(2);
        std::vector<size_t> refs;
        while(rest.starts_with("[S")) {
            auto end=rest.find("] ");
            if(end==rest.npos || end<3) invalid();
            size_t n=0;
            auto [p,ec]=std::from_chars(rest.data()+2,rest.data()+end,n);
            if(ec!=std::errc{} || p!=rest.data()+end || !n || n>articles.size() ||
               rest.substr(0,end+1)!=ref(n-1) || !used.insert(n-1).second) invalid();
            refs.push_back(n-1);
            rest.remove_prefix(end+2);
        }
        if(refs.empty() || !rest.starts_with("| ")) invalid();
        rest.remove_prefix(2);
        if(rest.empty()) invalid();
        if(std::all_of(refs.begin(),refs.end(),[&](auto i){return articles[i].summary.empty();})) {
            if(std::none_of(refs.begin(),refs.end(),[&](auto i){return rest==plain(articles[i].title);})) invalid();
        }
        body+="- "+markdown(std::string(rest));
        for(auto i:refs) body+=" [原文](<"+articles[i].link+">)";
        body+='\n';
    }
    return body;
}
}
