#pragma once
#import <Foundation/Foundation.h>
#include "Client.hpp"
#include <stdexcept>

namespace autodromo::online {
// Synchronous for the private network worker only. Limit decoded bytes
// (including compressed responses), refuse redirects and disable cookies.
struct Offline : std::runtime_error { using std::runtime_error::runtime_error; };
class Transport {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit Transport(const Account&);
    ~Transport();
    NSData* fetch(std::string path, bool post=false, NSData* data=nil,
                  std::size_t limit=65536, double timeout=10);
    NSDictionary* json(std::string path,bool post=false,NSData* body=nil,double timeout=10);
    std::string category,name;
};
[[noreturn]] void invalid();
std::string stringValue(id);
unsigned number(id,unsigned max=1000000000);
double bounded(id,double maximum);
}
