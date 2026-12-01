#include <newsbrief_collection/newsbrief_collection.hpp>
#include <newsbrief_model/newsbrief_model.hpp>
#include <newsbrief_store/newsbrief_store.hpp>
#include "collection.hpp"
#include "schedule.hpp"
#include <openssl/evp.h>
#include <toml++/toml.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <fstream>
#include <set>
#include <stdexcept>

namespace brief {
namespace {
class TopicBusy : public std::runtime_error {
public:
    TopicBusy() : std::runtime_error("topic busy") {}
};
class TopicLock {
    int fd;
public:
    explicit TopicLock(const Path& path) : fd(open(path.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600)) {
        if(fd<0) throw std::runtime_error("cannot open topic lock");
        if (flock(fd,LOCK_EX|LOCK_NB)<0) {
            const int error=errno;
            close(fd);
            if (error == EWOULDBLOCK) throw TopicBusy();
            throw std::runtime_error("cannot lock topic");
        }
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
Path lock_path(const Path& database, const std::string& topic) {
    return std::filesystem::weakly_canonical(database).string() + "." + topic + ".lock";
}
void check_provider(const std::string& provider) {
    if (provider != "deepseek" && provider != "qwen") throw std::runtime_error("choose deepseek or qwen");
}
Number collect(Store& db, const std::string& topic, const toml::table& config, const std::string& provider,
               const Path& model_diff, const std::vector<Path>& feed_files, const std::string& slot,
               Number window_end, Number days, std::optional<ScheduleRun> schedule = {}) {
    const bool offline=provider.empty();
    auto feeds=config["feeds"].as_array();
    if (!feeds || ((offline || !feed_files.empty()) && feed_files.size()!=feeds->size()))
        throw std::runtime_error("supply one file per configured feed");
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
            if(a.published && (*a.published>window_end || std::difftime(window_end,*a.published)>days*86400.0)) continue;
            ItemKey key{source,hash_id(a.id)};
            if(!batch.emplace(source,key.hash).second) continue;
            if(db.seen(topic,key)) { previously_seen_links.insert(a.link); continue; }
            processed.push_back(std::move(key));
            if(links.insert(a.link).second) candidates.push_back(std::move(a));
        }
    }
    std::erase_if(candidates,[&](const auto& a){return previously_seen_links.contains(a.link);});
    std::string body;
    if(!candidates.empty()) {
        auto lines=collection::draft(candidates);
        std::string diff;
        if(!offline) {
            try {
                auto reply=model::request(provider,config["editor_instruction"].value<std::string>().value(),lines,
                    config["token_budget"].value<Number>().value(),config["max_output_tokens"].value<Number>().value(),
                    [&]{db.start_model(topic,slot,provider,schedule);});
                if(reply.usage) db.record_usage(topic,slot,reply.usage->input,reply.usage->output);
                if(!reply.complete) throw std::runtime_error("incomplete model response");
                diff=std::move(reply.diff);
            } catch(const ScheduleChanged&) {
                throw;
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
    try { return db.finish_collection(topic,slot,std::time(nullptr),body,processed,collected,schedule); }
    catch(const ScheduleChanged&) { throw; }
    catch(const std::exception&) { db.block(topic,"publication failed"); throw; }
}
Number collect_manual(const Path& database, const std::string& topic, const std::string& provider,
                      const Path& diff, const std::vector<Path>& files) {
    Store db(database);
    if (!db.exists(topic)) throw std::runtime_error("unknown topic_id");
    TopicLock lock(lock_path(database,topic));
    db.require_active(topic);
    const auto config=toml::parse(db.config(topic));
    const auto slot=(provider.empty() ? "offline-" : "manual-")+
        std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    return collect(db,topic,config,provider,diff,files,slot,std::time(nullptr),
                   config["window_days"].value<Number>().value());
}
std::optional<Number> collect_scheduled(Store& db, const std::string& id, const std::string& default_provider,
                                       Number now, bool pending_only = false) {
    const auto state=db.schedule_state(id);
    if (!state.enabled || state.blocked || (pending_only && state.check==ScheduleCheck::regular)) return {};
    const auto config=toml::parse(state.config);
    const auto decision=collection::decide_schedule(state,config["schedule"].value<std::string>().value(),now);
    if (!decision) return {};
    if (decision->slot.empty()) {
        db.wait_for_next_slot(id,decision->run);
        return {};
    }
    const auto provider=config["model_provider"].value_or(default_provider);
    check_provider(provider);
    return collect(db,id,config,provider,{},{},decision->slot,decision->window_end,decision->days,decision->run);
}
}

Number collect_offline(const Path& database,const std::string& topic,const Path& diff,const std::vector<Path>& files) {
    return collect_manual(database,topic,"",diff,files);
}
Number collect_model(const Path& database,const std::string& topic,const std::string& provider,const std::vector<Path>& files) {
    check_provider(provider);
    return collect_manual(database,topic,provider,{},files);
}

TickResult tick(const Path& database,const std::string& default_provider,Number now) {
    Store db(database);
    TickResult result;
    for (const auto& topic : db.topics()) {
        const auto id=topic["topic_id"].get<std::string>();
        try {
            TopicLock lock(lock_path(database,id));
            const auto issue=collect_scheduled(db,id,default_provider,now);
            if (!issue) ++result.skipped;
            else if (*issue) ++result.published;
            else ++result.empty;
        } catch (const TopicBusy&) {
            ++result.skipped;
        } catch (const ScheduleChanged&) {
            ++result.skipped;
        } catch (const std::exception& error) {
            result.failures.push_back({id,error.what()});
        }
    }
    return result;
}
std::optional<Number> change_topic(const Path& database,const std::string& id,TopicAction action,
                                   const std::string& default_provider,Number now) {
    Store db(database);
    if (!db.exists(id)) throw std::runtime_error("unknown topic_id");
    TopicLock lock(lock_path(database,id));
    switch (action) {
    case TopicAction::disable:
        db.set_enabled(id,false);
        return {};
    case TopicAction::enable:
        db.set_enabled(id,true);
        break;
    case TopicAction::resume_deferred:
        db.resume(id,false);
        return {};
    case TopicAction::resume:
        db.resume(id);
        if (db.schedule_state(id).check!=ScheduleCheck::resume) return {};
        break;
    }
    return collect_scheduled(db,id,default_provider,now,true);
}
}
