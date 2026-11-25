#include <newsbrief_collection/newsbrief_collection.hpp>
#include <newsbrief_model/newsbrief_model.hpp>
#include <newsbrief_store/newsbrief_store.hpp>
#include "collection.hpp"
#include <openssl/evp.h>
#include <toml++/toml.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <set>
#include <stdexcept>

namespace brief {
namespace {
class TopicLock {
    int fd;
public:
    explicit TopicLock(const Path& path) : fd(open(path.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600)) {
        if(fd<0) throw std::runtime_error("cannot open topic lock");
        if(flock(fd,LOCK_EX|LOCK_NB)<0) { close(fd); throw std::runtime_error("topic busy"); }
    }
    ~TopicLock() { close(fd); }
};
std::string read_file(const Path& file) {
    std::ifstream in(file,std::ios::binary);
    if(!in) throw std::runtime_error("file unavailable");
    std::array<char,8192> chunk;
    std::string data;
    while(in) {
        in.read(chunk.data(),chunk.size());
        if(data.size()+in.gcount()>4*1024*1024) throw std::runtime_error("file too large");
        data.append(chunk.data(),in.gcount());
    }
    if(!in.eof() || in.bad()) throw std::runtime_error("file read failed");
    return data;
}
std::string hash_id(const std::string& value) {
    std::array<unsigned char,32> digest;
    if(EVP_Digest(value.data(),value.size(),digest.data(),nullptr,EVP_sha256(),nullptr)!=1)
        throw std::runtime_error("hash failed");
    constexpr char digits[]="0123456789abcdef";
    std::string out;
    for(auto b:digest) {out+=digits[b>>4]; out+=digits[b&15];}
    return out;
}
Number collect(const Path& database, const std::string& topic, const std::string& provider, const Path& model_diff,
                       const std::vector<Path>& feed_files) {
    const bool offline=provider.empty();
    Store db(database);
    if(!db.exists(topic)) throw std::runtime_error("unknown topic_id");
    TopicLock lock(database.string()+"."+topic+".lock");
    db.require_active(topic);
    auto config=toml::parse(db.config(topic));
    auto feeds=config["feeds"].as_array();
    if(!feeds || ((offline || !feed_files.empty()) && feed_files.size()!=feeds->size())) throw std::runtime_error("supply one file per configured feed");
    const auto now=std::time(nullptr);
    auto days=config["window_days"].value<Number>().value();
    std::set<std::pair<std::string,std::string>> batch;
    std::set<std::string> links, previously_seen_links;
    std::vector<ItemKey> processed;
    std::vector<collection::Article> candidates;
    std::string errors;
    bool collected=false;
    for(size_t i=0;i<feeds->size();++i) {
        const auto source=(*feeds)[i].value<std::string>().value();
        std::vector<collection::Article> articles;
        try { articles=collection::parse_feed(feed_files.empty() ? collection::fetch_feed(source) : read_file(feed_files[i])); }
        catch(const std::runtime_error& e) {
            errors+="- 来源 "+std::to_string(i+1)+"："+e.what()+"\n";
            continue;
        }
        collected=true;
        for(auto& a:articles) {
            if(a.published && (*a.published>now || std::difftime(now,*a.published)>days*86400.0)) continue;
            ItemKey key{source,hash_id(a.id)};
            if(!batch.emplace(source,key.hash).second) continue;
            if(db.seen(topic,key)) { previously_seen_links.insert(a.link); continue; }
            processed.push_back(std::move(key));
            if(links.insert(a.link).second) candidates.push_back(std::move(a));
        }
    }
    std::erase_if(candidates,[&](const auto& a){return previously_seen_links.contains(a.link);});
    auto slot=(offline ? "offline-" : "manual-")+std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    std::string body;
    if(!candidates.empty()) {
        auto lines=collection::draft(candidates);
        std::string diff;
        if(!offline) {
            try {
                auto reply=model::request(provider,config["editor_instruction"].value<std::string>().value(),lines,
                    config["token_budget"].value<Number>().value(),config["max_output_tokens"].value<Number>().value(),
                    [&]{db.start_model(topic,slot,provider);});
                if(reply.usage) db.record_usage(topic,slot,reply.usage->input,reply.usage->output);
                if(!reply.complete) throw std::runtime_error("incomplete model response");
                diff=std::move(reply.diff);
            } catch(const std::runtime_error& e) {
                db.block(topic,e.what());
                throw;
            }
        }
        try { body=collection::edit(candidates,lines,offline ? read_file(model_diff) : diff); }
        catch(const std::exception&) {
            db.block(topic,"invalid model diff");
            throw std::runtime_error("invalid model diff; topic suspended");
        }
    }
    if(!errors.empty()) body+=(body.empty() ? "" : "\n")+std::string("## 采集异常\n\n")+errors;
    try { return db.finish_collection(topic,slot,std::time(nullptr),body,processed,collected); }
    catch(const std::exception&) { db.block(topic,"publication failed"); throw; }
}
}

Number collect_offline(const Path& database,const std::string& topic,const Path& diff,const std::vector<Path>& files) {
    return collect(database,topic,"",diff,files);
}
Number collect_model(const Path& database,const std::string& topic,const std::string& provider,const std::vector<Path>& files) {
    if(provider!="deepseek" && provider!="qwen") throw std::runtime_error("choose deepseek or qwen");
    return collect(database,topic,provider,{},files);
}
}
