sqlite3_prepare_v2(db,
                   "INSERT OR IGNORE INTO users(name,email,salt,password_hash,role,created_at) "
                   "VALUES(?,?,?,?,?,?)",
                   -1,
                   &u,
                   nullptr);
string adminSalt = "admin-demo-salt", adminPass = hashPassword("DemoPass123!", adminSalt);
sqlite3_bind_text(u, 1, "Hospital Administrator", -1, SQLITE_STATIC);
sqlite3_bind_text(u, 2, "admin.demo@hms.local", -1, SQLITE_STATIC);
sqlite3_bind_text(u, 3, adminSalt.c_str(), -1, SQLITE_TRANSIENT);
sqlite3_bind_text(u, 4, adminPass.c_str(), -1, SQLITE_TRANSIENT);
sqlite3_bind_text(u, 5, "admin", -1, SQLITE_STATIC);
sqlite3_bind_text(u, 6, t.c_str(), -1, SQLITE_TRANSIENT);
sqlite3_step(u);
sqlite3_finalize(u);
}
}
string queryJson(const string& sql)
{
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK)
        throw runtime_error(sqlite3_errmsg(db));
    string out = "[";
    bool first = true;
    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW)
    {
        if (!first)
            out += ",";
        first = false;
        out += "{";
        for (int i = 0; i < sqlite3_column_count(st); ++i)
        {
            if (i)
                out += ",";
            const char* n = sqlite3_column_name(st, i);
            const unsigned char* v = sqlite3_column_text(st, i);
            out += "\"" + string(n) + "\":\"" + jsonEscape(v ? (const char*)v : "") + "\"";
        }
        out += "}";
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE)
        throw runtime_error(sqlite3_errmsg(db));
    return out + "]";
}
void audit(int actor, const string& action, const string& details)
{
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(db,
                       "INSERT INTO audit_log(actor_id,action,details,created_at) VALUES(?,?,?,?)",
                       -1,
                       &s,
                       nullptr);
    sqlite3_bind_int(s, 1, actor);
    sqlite3_bind_text(s, 2, action.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 3, details.c_str(), -1, SQLITE_TRANSIENT);
    string t = now();
    sqlite3_bind_text(s, 4, t.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
}
void notify(int user, const string& message)
{
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(
        db, "INSERT INTO notifications(user_id,message,created_at) VALUES(?,?,?)", -1, &s, nullptr);
    sqlite3_bind_int(s, 1, user);
    sqlite3_bind_text(s, 2, message.c_str(), -1, SQLITE_TRANSIENT);
    string t = now();
    sqlite3_bind_text(s, 3, t.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
}
http::response<http::string_body>
reply(http::status status, const string& body, unsigned version, bool cors = true)
{
    http::response<http::string_body> r{status, version};
    r.set(http::field::server, "HMS-Demo");
    r.set(http::field::content_type, "application/json; charset=utf-8");
    (void)cors;
    r.body() = body;
    r.prepare_payload();
    return r;
}
http::response<http::string_body> handle(const http::request<http::string_body>& req)
{
    string target(req.target());
    string method(req.method_string());
    if (method == "OPTIONS")
        return reply(http::status::no_content, "", req.version());
    if (method == "GET" && (target == "/" || target == "/index.html" || target == "/app.js" ||
                            target == "/styles.css"))
    {
        string path =
            target == "/" || target == "/index.html" ? "public/index.html" : "public" + target;
        ifstream f(path, ios::binary);
        if (!f)
        {
            http::response<http::string_body> r{http::status::not_found, req.version()};
            r.body() = "Not found";
            r.prepare_payload();
            return r;
        }
        string body((istreambuf_iterator<char>(f)), {});
        http::response<http::string_body> r{http::status::ok, req.version()};
        r.set(http::field::server, "HMS-Demo");
        r.set(http::field::content_type,
              target == "/app.js"       ? "application/javascript"
              : target == "/styles.css" ? "text/css"
                                        : "text/html; charset=utf-8");
        r.body() = body;
        r.prepare_payload();
        return r;
    }
    try
    {
        lock_guard<mutex> lock(dbMutex);
        if (method == "GET" && target == "/api/health")
            return reply(http::status::ok,
                         "{\"status\":\"ok\",\"application\":\"Hospital Management System\"}",
                         req.version());
        if (method == "GET" && target == "/api/hospitals")
            return reply(http::status::ok,
                         queryJson("SELECT id,name,city,address,phone FROM hospitals ORDER BY name"),
                         req.version());
        if (method == "GET" && target == "/api/departments")
            return reply(http::status::ok,
                         queryJson("SELECT d.id,d.name,d.hospital_id,h.name AS hospital FROM departments d JOIN hospitals h ON h.id=d.hospital_id ORDER BY h.name,d.name"),
                         req.version());
        if (method == "GET" && target.rfind("/api/doctors", 0) == 0)
            return reply(
                http::status::ok,
                queryJson("SELECT d.id,u.name AS doctor,h.name AS "
                          "hospital,h.city,d.specialty,d.fee,d.available,COALESCE(dep.name,'') AS department,COALESCE(ROUND(AVG(r."
                          "rating),1),0) AS rating FROM doctors d JOIN users u ON u.id=d.user_id "
                          "JOIN hospitals h ON h.id=d.hospital_id LEFT JOIN departments dep ON dep.id=d.department_id LEFT JOIN ratings r ON "
                          "r.doctor_id=d.id GROUP BY d.id ORDER BY u.name"),
                req.version());
        string authHeader(req[http::field::authorization]);
        string token;
        if (authHeader.rfind("Bearer ", 0) == 0)
            token = authHeader.substr(7);
        int actor = 0;
        string actorRole;
        if (!token.empty() && sessions.count(token))
        {
            actor = sessions[token];
            actorRole = sessionRoles[token];
        }
        bool publicEndpoint =
            (method == "POST" && (target == "/api/register" || target == "/api/login"));
        if (!publicEndpoint && actor == 0)
            return reply(http::status::unauthorized,
                         "{\"error\":\"Please sign in to continue.\"}",
                         req.version());
        if (method == "POST" && target == "/api/register")
        {
            string name = getField(req.body(), "name"), email = getField(req.body(), "email"),
                   pass = getField(req.body(), "password"), role = getField(req.body(), "role");
            if (name.empty() || email.empty() || pass.size() < 8 || (role != "patient"))
                return reply(http::status::bad_request,
                             "{\"error\":\"Provide name, email, password (8+ characters), and "
                             "patient or doctor role.\"}",
                             req.version());
            string salt = randomSalt(), ph = hashPassword(pass, salt), t = now();
            sqlite3_stmt* s = nullptr;
            sqlite3_prepare_v2(db,
                               "INSERT INTO users(name,email,salt,password_hash,role,created_at) "
                               "VALUES(?,?,?,?,?,?)",
                               -1,
                               &s,
                               nullptr);
            sqlite3_bind_text(s, 1, name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(s, 2, email.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(s, 3, salt.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(s, 4, ph.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(s, 5, role.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(s, 6, t.c_str(), -1, SQLITE_TRANSIENT);
            int rc = sqlite3_step(s);
            sqlite3_finalize(s);
            if (rc != SQLITE_DONE)
                return reply(http::status::conflict,
                             "{\"error\":\"Email is already registered.\"}",
                             req.version());
            int id = (int)sqlite3_last_insert_rowid(db);
            audit(id, "register", "New " + role + " account");
            string tok = randomSalt() + randomSalt();
            sessions[tok] = id;
            sessionRoles[tok] = role;
            return reply(http::status::created,
                         "{\"id\":" + to_string(id) + ",\"name\":\"" + jsonEscape(name) +
                             "\",\"role\":\"" + role + "\",\"token\":\"" + tok + "\"}",
                         req.version());
        }
