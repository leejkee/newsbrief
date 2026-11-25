#include <newsbrief_collection/newsbrief_collection.hpp>
#include <newsbrief_api/newsbrief_api.hpp>
#include <newsbrief_store/newsbrief_store.hpp>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <vector>

int main(int argc, char** argv) {
    using namespace brief;
    try {
        const char* env = std::getenv("NEWSBRIEF_DB");
        Path path = env ? env : "newsbrief.sqlite3";
        std::vector<std::string> args(argv+1,argv+argc);
        if(args.size()==3 && args[0]=="topic" && args[1]=="add") {
            std::cout << Store(path).add(args[2]) << '\n';
        } else if((args.size()>=4 && args[0]=="collect-offline") || (args.size()>=3 && args[0]=="collect")) {
            std::vector<Path> feeds(args.begin()+3,args.end());
            auto issue=args[0]=="collect" ? collect_model(path,args[1],args[2],feeds) : collect_offline(path,args[1],args[2],feeds);
            if(issue) std::cout << "published " << issue << '\n';
            else std::cout << "empty\n";
        } else if(args.size()==3 && args[0]=="topic" && args[1]=="resume") {
            Store(path).resume(args[2]);
        } else if(args.size()==3 && args[0]=="topic" && args[1]=="export") {
            std::cout << Store(path,true).config(args[2]) << '\n';
        } else if(args.size()==3 && args[0]=="topic" && args[1]=="reload") {
            Store(path).reload(args[2]);
        } else if(args == std::vector<std::string>{"topic","status"}) {
            std::cout << Store(path).topics(true).dump(2) << '\n';
        } else if(args == std::vector<std::string>{"cleanup"}) {
            Store(path).cleanup(std::time(nullptr));
        } else if(!args.empty() && args[0]=="serve" && args.size()<=2) {
            int port = 8080;
            if(args.size()==2) {
                size_t consumed;
                port = std::stoi(args[1],&consumed);
                if(consumed != args[1].size() || port<1 || port>65535) throw std::runtime_error("invalid port");
            }
            Store(path,true).topics();
            httplib::Server server;
            routes(server,path);
            if(!server.listen("127.0.0.1",port)) throw std::runtime_error("listen failed");
        } else {
            std::cerr << "newsbrief topic add FILE | topic export ID | topic reload DIR | topic status | topic resume ID | collect-offline ID DIFF FEED... | collect ID deepseek|qwen [FEED...] | serve [PORT] | cleanup\n";
            return 2;
        }
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
