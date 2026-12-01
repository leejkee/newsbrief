#include <newsbrief_store/newsbrief_store.hpp>
#include "sqlite.hpp"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <toml++/toml.h>
#include <algorithm>
#include <array>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace brief {
using detail::check;
using detail::exec;
using detail::Statement;
using detail::Transaction;

namespace {
std::string new_id() {
    std::array<unsigned char,32> random{}, digest{};
    if (RAND_bytes(random.data(),random.size()) != 1 ||
        EVP_Digest(random.data(),random.size(),digest.data(),nullptr,EVP_sha256(),nullptr) != 1)
        throw std::runtime_error("ID generation failed");
    std::string id;
    for (auto byte : digest) {
        constexpr char hex[] = "0123456789abcdef";
        id += hex[byte >> 4]; id += hex[byte & 15];
    }
    return id;
}
template<class T> T field(const toml::table& t, const char* key) {
    auto v = t[key].value_exact<T>();
    if (!v) throw std::runtime_error(std::string("invalid field: ") + key);
    return *v;
}
std::vector<std::string> feed_urls(const toml::table& config) {
    const auto* feeds=config["feeds"].as_array();
    if (!feeds || feeds->empty()) throw std::runtime_error("feeds required");
    static const std::regex pattern(R"(https?://[^/\s]+[^\s]*)");
    std::vector<std::string> urls;
    urls.reserve(feeds->size());
    for (const auto& entry : *feeds) {
        auto url=entry.value_exact<std::string>();
        if (!url || !std::regex_match(*url,pattern)) throw std::runtime_error("invalid feed URL");
        urls.push_back(std::move(*url));
    }
    return urls;
}
void request_check(sqlite3* db, const std::string& id, ScheduleCheck check_kind) {
    Statement q(db, R"(UPDATE topic_schedule SET check_kind=?,generation=generation+1 WHERE topic_id=?)");
    q.bind(1,static_cast<Number>(check_kind)); q.bind(2,id); q.next();
}
void save(sqlite3* db, const toml::table& t, const std::string& id, bool create) {
    auto name = field<std::string>(t,"name");
    auto schedule = field<std::string>(t,"schedule");
    static const std::regex pattern(R"(([0-9]|[1-5][0-9]) ([0-9]|1[0-9]|2[0-3]) \* \* (\*|[0-6]))");
    auto retention = t["retention_days"].value_or(Number{14});
    auto limit = field<Number>(t,"max_output_tokens");
    if (name.empty() || !std::regex_match(schedule,pattern) ||
        field<Number>(t,"window_days") <= 0 || retention <= 0 ||
        limit <= 0 || field<Number>(t,"token_budget") <= limit ||
        field<std::string>(t,"editor_instruction").empty() ||
        t["timezone"].value_or(std::string("Asia/Shanghai")) != "Asia/Shanghai")
        throw std::runtime_error("invalid topic configuration");
    if(t.contains("retention_days")) field<Number>(t,"retention_days");
    if(t.contains("timezone")) field<std::string>(t,"timezone");
    if(t.contains("notify_before_cleanup")) field<bool>(t,"notify_before_cleanup");
    feed_urls(t);
    if (t.contains("model_provider")) {
        auto provider = field<std::string>(t,"model_provider");
        if (provider != "deepseek" && provider != "qwen")
            throw std::runtime_error("invalid model_provider");
    }
    const auto enabled = field<bool>(t,"enabled");
    if (!create) {
        Statement previous(db,"SELECT enabled,config FROM topics WHERE topic_id=?");
        previous.bind(1,id);
        if (!previous.next()) throw std::runtime_error("unknown topic_id");
        auto old_config = toml::parse(previous.str(1));
        if (bool(previous.num(0)) != enabled || field<std::string>(old_config,"schedule") != schedule)
            request_check(db,id,ScheduleCheck::activation);
    }
    std::ostringstream config;
    config << t;
    Statement q(db,create ? "INSERT INTO topics(name,enabled,retention,config,topic_id) VALUES(?,?,?,?,?)" :
                           "UPDATE topics SET name=?,enabled=?,retention=?,config=? WHERE topic_id=?");
    q.bind(1,name); q.bind(2,enabled); q.bind(3,retention); q.bind(4,config.str()); q.bind(5,id);
    q.next();
    if (create) {
        Statement schedule_row(db,"INSERT INTO topic_schedule(topic_id) VALUES(?)");
        schedule_row.bind(1,id); schedule_row.next();
    }
}
}

Store::Store(const Path& path, bool readonly) : db_(nullptr) {
    try {
        int rc = sqlite3_open_v2(path.c_str(), &db_, readonly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE, nullptr);
        check(db_,rc);
        sqlite3_busy_timeout(db_,5000);
        if (readonly) return;
        exec(db_,"PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON;");
        Transaction tx(db_);
        exec(db_,R"(
CREATE TABLE IF NOT EXISTS topics(topic_id TEXT PRIMARY KEY,name TEXT NOT NULL,enabled INTEGER NOT NULL,
 retention INTEGER NOT NULL,config TEXT NOT NULL,last_issue_no INTEGER NOT NULL DEFAULT 0,
 last_collection_at INTEGER,blocked_reason TEXT);
CREATE TABLE IF NOT EXISTS topic_schedule(topic_id TEXT PRIMARY KEY REFERENCES topics,
 check_kind INTEGER NOT NULL DEFAULT 1,generation INTEGER NOT NULL DEFAULT 1,through_at INTEGER);
INSERT INTO topic_schedule(topic_id) SELECT topic_id FROM topics
 WHERE topic_id NOT IN (SELECT topic_id FROM topic_schedule);
CREATE TABLE IF NOT EXISTS runs(run_id INTEGER PRIMARY KEY,topic_id TEXT NOT NULL REFERENCES topics,
 slot TEXT NOT NULL,status TEXT NOT NULL,UNIQUE(topic_id,slot));
CREATE TABLE IF NOT EXISTS model_calls(topic_id TEXT NOT NULL REFERENCES topics,slot TEXT NOT NULL,
 provider TEXT NOT NULL,prompt_tokens INTEGER,completion_tokens INTEGER,PRIMARY KEY(topic_id,slot));
CREATE TABLE IF NOT EXISTS seen_items(topic_id TEXT NOT NULL REFERENCES topics,source TEXT NOT NULL,
 item_hash TEXT NOT NULL,first_processed_at INTEGER NOT NULL,PRIMARY KEY(topic_id,source,item_hash));
CREATE TABLE IF NOT EXISTS issues(topic_id TEXT NOT NULL REFERENCES topics,issue_no INTEGER NOT NULL,
 run_id INTEGER UNIQUE NOT NULL REFERENCES runs,generated_at INTEGER NOT NULL,generated_on TEXT NOT NULL,
 body_md TEXT NOT NULL,PRIMARY KEY(topic_id,issue_no));
)");
        tx.commit();
    } catch (...) { sqlite3_close(db_); throw; }
}
Store::~Store() { sqlite3_close(db_); }
std::string Store::add(const Path& path) {
    auto config = toml::parse_file(path.string());
    if(config.contains("topic_id")) throw std::runtime_error("new topic already has an ID");
    Transaction tx(db_);
    auto id = new_id();
    while(exists(id)) id = new_id();
    config.insert("topic_id",id);
    save(db_,config,id,true);
    tx.commit();
    return id;
}
std::string Store::config(const std::string& id) {
    Statement q(db_,"SELECT config FROM topics WHERE topic_id=?");
    q.bind(1,id);
    if (!q.next()) throw std::runtime_error("unknown topic_id");
    return q.str(0);
}
void Store::reload(const Path& dir) {
    Transaction tx(db_);
    std::set<std::string> ids;
    for (const auto& file : std::filesystem::directory_iterator(dir)) {
        if(file.path().extension() != ".toml") continue;
        auto t = toml::parse_file(file.path().string());
        auto id = field<std::string>(t,"topic_id");
        if (!ids.insert(id).second) throw std::runtime_error("duplicate topic_id");
        save(db_,t,id,false);
    }
    tx.commit();
}
std::vector<std::string> Store::feeds(const std::string& id) {
    return feed_urls(toml::parse(config(id)));
}

bool Store::change_feed(const std::string& id, const std::string& url, FeedAction action) {
    Transaction tx(db_);
    auto settings=toml::parse(config(id));
    auto urls=feed_urls(settings);
    if (action==FeedAction::add) {
        if (std::ranges::find(urls,url)!=urls.end()) return false;
        urls.push_back(url);
    } else {
        if (std::erase(urls,url)==0) return false;
        if (urls.empty()) throw std::runtime_error("cannot remove the topic's last feed");
    }
    toml::array updated;
    for (const auto& configured_url : urls) updated.push_back(configured_url);
    settings.insert_or_assign("feeds",std::move(updated));
    save(db_,settings,id,false);
    tx.commit();
    return true;
}

Json Store::topics(bool status) {
    Statement q(db_,"SELECT topic_id,name,enabled,last_issue_no,blocked_reason FROM topics ORDER BY topic_id");
    Json rows = Json::array();
    while(q.next()) {
        Json row = {{"topic_id",q.str(0)},{"name",q.str(1)}};
        if(status) row.update(Json{{"enabled",bool(q.num(2))},{"last_issue_no",q.num(3)},{"blocked_reason",q.str(4)}});
        rows.push_back(row);
    }
    return rows;
}
bool Store::exists(const std::string& id) {
    Statement q(db_,"SELECT 1 FROM topics WHERE topic_id=?"); q.bind(1,id); return q.next();
}
Json Store::issues(const std::string& id) {
    Statement q(db_,"SELECT issue_no,generated_on FROM issues WHERE topic_id=? ORDER BY issue_no DESC");
    q.bind(1,id);
    Json rows = Json::array();
    while(q.next()) rows.push_back({{"issue_no",q.num(0)},{"generated_on",q.str(1)}});
    return rows;
}
Json Store::issue(const std::string& id, Number number) {
    Statement q(db_, number ? "SELECT issue_no,generated_on,body_md FROM issues WHERE topic_id=? AND issue_no=?" :
                              "SELECT issue_no,generated_on,body_md FROM issues WHERE topic_id=? ORDER BY issue_no DESC LIMIT 1");
    q.bind(1,id);
    if(number) q.bind(2,number);
    if(!q.next()) return nullptr;
    return {{"topic_id",id},{"issue_no",q.num(0)},{"generated_on",q.str(1)},{"body_md",q.str(2)}};
}
Number Store::publish(const std::string& id,const std::string& slot,Number ts,const std::string& body) {
    if(body.empty() || slot.empty()) throw std::runtime_error("empty publication");
    return finish_collection(id,slot,ts,body,{},false);
}
bool Store::seen(const std::string& id, const ItemKey& key) {
    Statement q(db_,"SELECT 1 FROM seen_items WHERE topic_id=? AND source=? AND item_hash=?");
    q.bind(1,id); q.bind(2,key.source); q.bind(3,key.hash);
    return q.next();
}
void Store::require_active(const std::string& id) {
    Statement q(db_,"SELECT 1 FROM topics WHERE topic_id=? AND enabled=1 AND blocked_reason IS NULL");
    q.bind(1,id);
    if (!q.next()) throw std::runtime_error("topic unavailable");
}
ScheduleState Store::schedule_state(const std::string& id) {
    Statement q(db_,R"(SELECT config,enabled,blocked_reason IS NOT NULL,check_kind,generation,
                        last_collection_at,through_at FROM topics JOIN topic_schedule USING(topic_id)
                        WHERE topic_id=?)");
    q.bind(1,id);
    if (!q.next()) throw std::runtime_error("unknown topic_id");
    ScheduleState state{q.str(0),bool(q.num(1)),bool(q.num(2)),static_cast<ScheduleCheck>(q.num(3)),q.num(4),{},{}};
    if (!q.is_null(5)) state.last_collection = q.num(5);
    if (!q.is_null(6)) state.through = q.num(6);
    return state;
}
void Store::set_enabled(const std::string& id,bool enabled) {
    Transaction tx(db_);
    auto settings = toml::parse(config(id));
    settings.insert_or_assign("enabled",enabled);
    save(db_,settings,id,false);
    tx.commit();
}
void Store::require_schedule(const std::string& id,Number generation) {
    Statement q(db_,R"(SELECT 1 FROM topic_schedule JOIN topics USING(topic_id)
                         WHERE topic_id=? AND generation=? AND enabled=1)");
    q.bind(1,id); q.bind(2,generation);
    if (!q.next()) throw ScheduleChanged();
}
void Store::advance_schedule(const std::string& id,ScheduleRun run) {
    Statement q(db_,R"(UPDATE topic_schedule SET check_kind=0,
                       through_at=MAX(COALESCE(through_at,?),?) WHERE topic_id=?)");
    q.bind(1,run.through); q.bind(2,run.through); q.bind(3,id); q.next();
}
void Store::wait_for_next_slot(const std::string& id,ScheduleRun run) {
    Transaction tx(db_);
    require_schedule(id,run.generation);
    require_active(id);
    advance_schedule(id,run);
    tx.commit();
}
void Store::start_model(const std::string& id,const std::string& slot,const std::string& provider,
                        std::optional<ScheduleRun> schedule) {
    Transaction tx(db_);
    if (schedule) require_schedule(id,schedule->generation);
    require_active(id);
    Statement call(db_,"INSERT INTO model_calls(topic_id,slot,provider) VALUES(?,?,?)");
    call.bind(1,id); call.bind(2,slot); call.bind(3,provider); call.next();
    block(id,"model request pending: "+slot);
    tx.commit();
}
void Store::record_usage(const std::string& id,const std::string& slot,Number input,Number output) {
    Statement q(db_,"UPDATE model_calls SET prompt_tokens=?,completion_tokens=? WHERE topic_id=? AND slot=?");
    q.bind(1,input); q.bind(2,output); q.bind(3,id); q.bind(4,slot); q.next();
}
void Store::block(const std::string& id, const std::string& reason) {
    Statement q(db_,"UPDATE topics SET blocked_reason=? WHERE topic_id=? AND (blocked_reason IS NULL OR blocked_reason LIKE 'model request pending: %')");
    q.bind(1,reason); q.bind(2,id); q.next();
}
void Store::resume(const std::string& id, bool request_collection) {
    Transaction tx(db_);
    if (!exists(id)) throw std::runtime_error("unknown topic_id");
    Statement q(db_,"UPDATE topics SET blocked_reason=NULL WHERE topic_id=? AND blocked_reason IS NOT NULL");
    q.bind(1,id); q.next();
    if (sqlite3_changes(db_))
        request_check(db_,id,request_collection ? ScheduleCheck::resume : ScheduleCheck::activation);
    tx.commit();
}
Number Store::finish_collection(const std::string& id, const std::string& slot, Number ts,
                               const std::string& body, const std::vector<ItemKey>& processed,
                               bool collected,std::optional<ScheduleRun> schedule) {
    Transaction tx(db_);
    if (schedule) require_schedule(id,schedule->generation);
    Statement clear(db_,"UPDATE topics SET blocked_reason=NULL WHERE topic_id=? AND blocked_reason=?");
    clear.bind(1,id); clear.bind(2,"model request pending: "+slot); clear.next();
    require_active(id);
    Statement run(db_,"INSERT INTO runs(topic_id,slot,status) VALUES(?,?,?)");
    run.bind(1,id); run.bind(2,slot); run.bind(3,body.empty() ? "empty" : "published"); run.next();
    Number run_id = sqlite3_last_insert_rowid(db_);
    for (const auto& key : processed) {
        Statement item(db_,"INSERT INTO seen_items VALUES(?,?,?,?)");
        item.bind(1,id); item.bind(2,key.source); item.bind(3,key.hash); item.bind(4,ts); item.next();
    }
    if (collected) {
        Statement q(db_,"UPDATE topics SET last_collection_at=? WHERE topic_id=?");
        q.bind(1,ts); q.bind(2,id); q.next();
    }
    if (schedule) advance_schedule(id,*schedule);
    if (body.empty()) { tx.commit(); return 0; }
    Statement advance(db_,"UPDATE topics SET last_issue_no=last_issue_no+1 WHERE topic_id=? RETURNING last_issue_no");
    advance.bind(1,id); advance.next();
    Number n = advance.num(0);
    advance.next();
    Statement insert(db_,"INSERT INTO issues VALUES(?,?,?,?,date(?,'unixepoch','+8 hours'),?)");
    insert.bind(1,id); insert.bind(2,n); insert.bind(3,run_id); insert.bind(4,ts); insert.bind(5,ts); insert.bind(6,body);
    insert.next(); tx.commit(); return n;
}
void Store::cleanup(Number ts) {
    Statement q(db_,R"(DELETE FROM issues WHERE generated_on < date(?,'unixepoch','+8 hours',
        '-' || (SELECT retention FROM topics WHERE topics.topic_id=issues.topic_id) || ' days'))");
    q.bind(1,ts); q.next();
}
}
