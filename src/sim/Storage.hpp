#pragma once
#include "Records.hpp"
#include <sqlite3.h>
#include <cstring>
#include <stdexcept>

namespace autodromo::storage {
[[noreturn]] inline void failed(sqlite3* db) {
    if(sqlite3_extended_errcode(db)==SQLITE_CONSTRAINT_UNIQUE)
        throw std::invalid_argument("Ese nombre ya está en uso");
    throw std::runtime_error(sqlite3_errmsg(db));
}
inline void run(sqlite3* db,const char* sql) {
    if(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)!=SQLITE_OK) failed(db);
}
class Transaction {
    sqlite3* db;
public:
    explicit Transaction(sqlite3* d):db(d) {run(db,"BEGIN IMMEDIATE");}
    ~Transaction(){if(db)sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);}
    void commit(){run(db,"COMMIT");db=nullptr;}
};
class Query {
    sqlite3* db;
    sqlite3_stmt* stmt{};
    void check(int result) const {if(result!=SQLITE_OK) failed(db);}
public:
    Query(sqlite3* d,const char* sql):db(d) {
        check(sqlite3_prepare_v2(db,sql,-1,&stmt,nullptr));
    }
    ~Query(){sqlite3_finalize(stmt);}
    Query(const Query&)=delete;
    Query& operator=(const Query&)=delete;
    void integer(int n,std::int64_t v){check(sqlite3_bind_int64(stmt,n,v));}
    void real(int n,double v){check(sqlite3_bind_double(stmt,n,v));}
    void text(int n,std::string_view s){check(sqlite3_bind_text(stmt,n,s.data(),int(s.size()),SQLITE_TRANSIENT));}
    void blob(int n,std::span<const std::byte> b){
        check(sqlite3_bind_blob64(stmt,n,b.data(),b.size(),SQLITE_STATIC));
    }
    void bind(RecordKey k,bool preferences=false) {
        integer(1,k.driver);
        integer(2,unsigned(k.car));
        integer(3,unsigned(k.circuit));
        integer(4,unsigned(k.weather));
        integer(5,preferences?k.aids.mask():unsigned(k.aids.active()));
    }
    bool next(){
        auto result=sqlite3_step(stmt);
        if(result==SQLITE_ROW) return true;
        if(result!=SQLITE_DONE) failed(db);
        return false;
    }
    void reset(){check(sqlite3_reset(stmt));}
    std::int64_t number(int col) const {return sqlite3_column_int64(stmt,col);}
    double seconds(int col) const {return sqlite3_column_double(stmt,col);}
    std::string string(int col) const {
        auto* p=sqlite3_column_text(stmt,col);
        return p?std::string(reinterpret_cast<const char*>(p),sqlite3_column_bytes(stmt,col)):std::string{};
    }
    std::span<const std::byte> bytes(int col) const {
        auto* p=static_cast<const std::byte*>(sqlite3_column_blob(stmt,col));
        return {p,p?std::size_t(sqlite3_column_bytes(stmt,col)):0};
    }
    Career career(int col=0) const {
        return {number(col),number(col+1),unsigned(number(col+2)),unsigned(number(col+3)),
                unsigned(number(col+4)),unsigned(number(col+5))};
    }
    DriverProfile profile() const {
        auto name=string(1);
        if(number(0)<=0 || !RecordBook::validName(name) || number(2)<0 ||
           number(2)>=int(cars.size()) || number(3)<0 || number(3)>=int(circuits.size()) ||
           number(4)<0 || number(4)>int(Weather::storm) || number(5)<0 || number(5)>15)
            throw std::runtime_error("Perfil local no válido");
        return {number(0),std::move(name),Car(number(2)),Circuit(number(3)),
                Weather(number(4)),DrivingAids::unpack(unsigned(number(5))),career(6)};
    }
    LapTimes times() const {
        LapTimes result{seconds(0),{seconds(1),seconds(2),seconds(3)}};
        auto data=bytes(4);
        if(data.size()!=sizeof(result.corners)) throw std::runtime_error("Parciales no válidos");
        std::memcpy(&result.corners,data.data(),data.size());
        return result;
    }
};
}
