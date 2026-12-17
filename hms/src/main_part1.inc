#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/asio.hpp>
#include <sqlite3.h>
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <iomanip>
#include <ctime>
#include <algorithm>
#include <thread>
#include <cstdio>
#include <cctype>
#include <utility>

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;
using tcp = net::ip::tcp;
using namespace std;
static sqlite3* db = nullptr;
static mutex dbMutex;
static map<string, int> sessions;
static map<string, string> sessionRoles;

string jsonEscape(const string& s)
{
    string o;
    for (unsigned char c : s)
    {
        switch (c)
        {
        case '"':
            o += "\\\"";
            break;
        case '\\':
            o += "\\\\";
            break;
        case '\n':
            o += "\\n";
            break;
        case '\r':
            o += "\\r";
            break;
        case '\t':
            o += "\\t";
            break;
        default:
            if (c < 32)
            {
                char b[7];
                snprintf(b, sizeof b, "\\u%04x", c);
                o += b;
            }
            else
                o += char(c);
        }
    }
    return o;
}
string getField(const string& body, const string& key)
{
    string needle = "\"" + key + "\"";
    size_t p = body.find(needle);
    if (p == string::npos)
        return "";
    p = body.find(':', p + needle.size());
    if (p == string::npos)
        return "";
    ++p;
    while (p < body.size() && isspace((unsigned char)body[p]))
        ++p;
    if (p < body.size() && body[p] == '"')
    {
        ++p;
        string v;
        bool esc = false;
        for (; p < body.size(); ++p)
        {
            char c = body[p];
            if (esc)
            {
                v += c;
                esc = false;
            }
            else if (c == '\\')
                esc = true;
            else if (c == '"')
                break;
            else
                v += c;
        }
        return v;
    }
    size_t e = p;
    while (e < body.size() && body[e] != ',' && body[e] != '}' && !isspace((unsigned char)body[e]))
        ++e;
    return body.substr(p, e - p);
}
string hashPassword(const string& pass, const string& salt)
{
    unsigned char digest[32];
    if (PKCS5_PBKDF2_HMAC(pass.c_str(),
                          (int)pass.size(),
                          (const unsigned char*)salt.data(),
                          (int)salt.size(),
                          120000,
                          EVP_sha256(),
                          sizeof(digest),
                          digest) != 1)
        throw runtime_error("Password hashing failed");
    stringstream ss;
    for (auto c : digest)
        ss << hex << setw(2) << setfill('0') << (int)c;
    return ss.str();
}
string randomSalt()
{
    unsigned char b[16];
    RAND_bytes(b, sizeof b);
    stringstream ss;
    for (auto c : b)
        ss << hex << setw(2) << setfill('0') << (int)c;
    return ss.str();
}
string now()
{
    time_t t = time(nullptr);
    tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tmv);
    return b;
}
bool isFutureAppointment(const string& value)
{
    tm requested{};
    istringstream input(value);
    input >> get_time(&requested, "%Y-%m-%d %H:%M");
    if (input.fail() || input.peek() != char_traits<char>::eof())
        return false;

    int year = requested.tm_year;
    int month = requested.tm_mon;
    int day = requested.tm_mday;
    int hour = requested.tm_hour;
    int minute = requested.tm_min;
    requested.tm_isdst = -1;
    time_t appointment = mktime(&requested);
    if (appointment == (time_t)-1)
        return false;

    // mktime normalizes invalid dates; reject values that changed during normalization.
    tm normalized{};
#ifdef _WIN32
    localtime_s(&normalized, &appointment);
#else
    localtime_r(&appointment, &normalized);
#endif
    if (normalized.tm_year != year || normalized.tm_mon != month || normalized.tm_mday != day ||
        normalized.tm_hour != hour || normalized.tm_min != minute)
        return false;

    return appointment > time(nullptr);
}
string trimWhitespace(const string& value)
{
    size_t first = value.find_first_not_of(" \t\n\r\f\v");
    if (first == string::npos)
        return "";
    size_t last = value.find_last_not_of(" \t\n\r\f\v");
    return value.substr(first, last - first + 1);
}
void execSql(const char* sql)
{
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK)
    {
        string e = err ? err : "database error";
        sqlite3_free(err);
        throw runtime_error(e);
    }
}
void initDb()
{
    if (sqlite3_open("hospital.db", &db) != SQLITE_OK)
        throw runtime_error("Could not open hospital.db");
    execSql("PRAGMA foreign_keys=ON;");
    execSql(R"SQL(
 CREATE TABLE IF NOT EXISTS users(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL,email TEXT UNIQUE NOT NULL,salt TEXT NOT NULL,password_hash TEXT NOT NULL,role TEXT NOT NULL CHECK(role IN ('patient','doctor','admin')),created_at TEXT NOT NULL);
 CREATE TABLE IF NOT EXISTS hospitals(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL,city TEXT NOT NULL,address TEXT NOT NULL,phone TEXT NOT NULL);
 CREATE TABLE IF NOT EXISTS departments(id INTEGER PRIMARY KEY AUTOINCREMENT,hospital_id INTEGER NOT NULL REFERENCES hospitals(id),name TEXT NOT NULL,UNIQUE(hospital_id,name));
 CREATE TABLE IF NOT EXISTS doctors(id INTEGER PRIMARY KEY AUTOINCREMENT,user_id INTEGER NOT NULL REFERENCES users(id),hospital_id INTEGER NOT NULL REFERENCES hospitals(id),specialty TEXT NOT NULL,fee REAL NOT NULL DEFAULT 0,available TEXT NOT NULL DEFAULT 'Mon-Fri',department_id INTEGER REFERENCES departments(id));
 CREATE TABLE IF NOT EXISTS appointments(id INTEGER PRIMARY KEY AUTOINCREMENT,patient_id INTEGER NOT NULL REFERENCES users(id),doctor_id INTEGER NOT NULL REFERENCES doctors(id),appointment_at TEXT NOT NULL,status TEXT NOT NULL DEFAULT 'booked' CHECK(status IN ('booked','cancelled','completed')),created_at TEXT NOT NULL);
 CREATE UNIQUE INDEX IF NOT EXISTS one_active_slot ON appointments(doctor_id,appointment_at) WHERE status='booked';
 CREATE TABLE IF NOT EXISTS records(id INTEGER PRIMARY KEY AUTOINCREMENT,patient_id INTEGER NOT NULL REFERENCES users(id),title TEXT NOT NULL,details TEXT NOT NULL,created_at TEXT NOT NULL);
 CREATE TABLE IF NOT EXISTS consents(id INTEGER PRIMARY KEY AUTOINCREMENT,patient_id INTEGER NOT NULL REFERENCES users(id),doctor_id INTEGER NOT NULL REFERENCES doctors(id),active INTEGER NOT NULL DEFAULT 1,updated_at TEXT NOT NULL,UNIQUE(patient_id,doctor_id));
 CREATE TABLE IF NOT EXISTS audit_log(id INTEGER PRIMARY KEY AUTOINCREMENT,actor_id INTEGER,action TEXT NOT NULL,details TEXT NOT NULL,created_at TEXT NOT NULL);
 CREATE TABLE IF NOT EXISTS notifications(id INTEGER PRIMARY KEY AUTOINCREMENT,user_id INTEGER NOT NULL REFERENCES users(id),message TEXT NOT NULL,read_flag INTEGER NOT NULL DEFAULT 0,created_at TEXT NOT NULL);
 CREATE TABLE IF NOT EXISTS ratings(id INTEGER PRIMARY KEY AUTOINCREMENT,patient_id INTEGER NOT NULL REFERENCES users(id),doctor_id INTEGER NOT NULL REFERENCES doctors(id),rating INTEGER NOT NULL CHECK(rating BETWEEN 1 AND 5),comment TEXT NOT NULL DEFAULT '',UNIQUE(patient_id,doctor_id));
 )SQL");
    bool hasDepartmentColumn = false;
    sqlite3_stmt* columns = nullptr;
    sqlite3_prepare_v2(db, "PRAGMA table_info(doctors)", -1, &columns, nullptr);
    while (sqlite3_step(columns) == SQLITE_ROW)
    {
        const unsigned char* columnName = sqlite3_column_text(columns, 1);
        if (columnName && string((const char*)columnName) == "department_id")
            hasDepartmentColumn = true;
    }
    sqlite3_finalize(columns);
    if (!hasDepartmentColumn)
        execSql("ALTER TABLE doctors ADD COLUMN department_id INTEGER REFERENCES departments(id);");
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM hospitals", -1, &st, nullptr);
    int count = 0;
    if (sqlite3_step(st) == SQLITE_ROW)
        count = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (count == 0)
    {
        execSql("INSERT INTO hospitals(name,city,address,phone) VALUES('Crescent General "
                "Hospital','Islamabad','F-8 Markaz, Islamabad','051-5550101'),('City Care Medical "
                "Centre','Rawalpindi','Satellite Town, Rawalpindi','051-5550202');");
        sqlite3_stmt* u = nullptr;
        string salt = "demo-salt", pass = hashPassword("DemoPass123!", salt), t = now();
        sqlite3_prepare_v2(
            db,
            "INSERT INTO users(name,email,salt,password_hash,role,created_at) VALUES(?,?,?,?,?,?)",
            -1,
            &u,
            nullptr);
        sqlite3_bind_text(u, 1, "Dr Ayesha Khan", -1, SQLITE_STATIC);
        sqlite3_bind_text(u, 2, "ayesha.demo@hms.local", -1, SQLITE_STATIC);
        sqlite3_bind_text(u, 3, salt.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(u, 4, pass.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(u, 5, "doctor", -1, SQLITE_STATIC);
        sqlite3_bind_text(u, 6, t.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(u);
        sqlite3_finalize(u);
        int uid = (int)sqlite3_last_insert_rowid(db);
        sqlite3_prepare_v2(db,
                           "INSERT INTO doctors(user_id,hospital_id,specialty,fee,available) "
                           "VALUES(?,1,'Cardiology',2500,'Mon-Fri')",
                           -1,
                           &u,
                           nullptr);
        sqlite3_bind_int(u, 1, uid);
        sqlite3_step(u);
        sqlite3_finalize(u);
        sqlite3_prepare_v2(
            db,
            "INSERT INTO users(name,email,salt,password_hash,role,created_at) VALUES(?,?,?,?,?,?)",
            -1,
            &u,
            nullptr);
        string salt2 = "demo-salt-2", pass2 = hashPassword("DemoPass123!", salt2);
        sqlite3_bind_text(u, 1, "Dr Hamza Malik", -1, SQLITE_STATIC);
        sqlite3_bind_text(u, 2, "hamza.demo@hms.local", -1, SQLITE_STATIC);
        sqlite3_bind_text(u, 3, salt2.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(u, 4, pass2.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(u, 5, "doctor", -1, SQLITE_STATIC);
        sqlite3_bind_text(u, 6, t.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(u);
        sqlite3_finalize(u);
        uid = (int)sqlite3_last_insert_rowid(db);
        sqlite3_prepare_v2(db,
                           "INSERT INTO doctors(user_id,hospital_id,specialty,fee,available) "
                           "VALUES(?,2,'Neurology',2000,'Tue-Sat')",
                           -1,
                           &u,
                           nullptr);
        sqlite3_bind_int(u, 1, uid);
        sqlite3_step(u);
        sqlite3_finalize(u);
