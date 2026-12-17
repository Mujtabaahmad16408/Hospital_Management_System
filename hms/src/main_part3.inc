if (method == "POST" && target == "/api/login")
{
    string email = getField(req.body(), "email"), pass = getField(req.body(), "password");
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(
        db, "SELECT id,name,role,salt,password_hash FROM users WHERE email=?", -1, &s, nullptr);
    sqlite3_bind_text(s, 1, email.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(s) != SQLITE_ROW)
    {
        sqlite3_finalize(s);
        return reply(http::status::unauthorized,
                     "{\"error\":\"Invalid email or password.\"}",
                     req.version());
    }
    int id = sqlite3_column_int(s, 0);
    string name = (const char*)sqlite3_column_text(s, 1),
           role = (const char*)sqlite3_column_text(s, 2),
           salt = (const char*)sqlite3_column_text(s, 3),
           stored = (const char*)sqlite3_column_text(s, 4);
    sqlite3_finalize(s);
    if (hashPassword(pass, salt) != stored)
        return reply(http::status::unauthorized,
                     "{\"error\":\"Invalid email or password.\"}",
                     req.version());
    audit(id, "login", "Successful login");
    string tok = randomSalt() + randomSalt();
    sessions[tok] = id;
    sessionRoles[tok] = role;
    return reply(http::status::ok,
                 "{\"id\":" + to_string(id) + ",\"name\":\"" + jsonEscape(name) + "\",\"role\":\"" +
                     role + "\",\"token\":\"" + tok + "\"}",
                 req.version());
}
if (method == "POST" && target == "/api/hospitals")
{
    if (actorRole != "admin")
        return reply(http::status::forbidden,
                     "{\"error\":\"Administrator access is required.\"}",
                     req.version());
    string name = getField(req.body(), "name"), city = getField(req.body(), "city"),
           address = getField(req.body(), "address"), phone = getField(req.body(), "phone");
    if (name.empty() || city.empty() || address.empty())
        return reply(http::status::bad_request,
                     "{\"error\":\"Hospital name, city and address are required.\"}",
                     req.version());
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(
        db, "INSERT INTO hospitals(name,city,address,phone) VALUES(?,?,?,?)", -1, &s, nullptr);
    sqlite3_bind_text(s, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, city.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 3, address.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 4, phone.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE)
        return reply(
            http::status::bad_request, "{\"error\":\"Could not create hospital.\"}", req.version());
    int hospitalId = (int)sqlite3_last_insert_rowid(db);
    audit(actor, "hospital_created", name);
    return reply(http::status::created, "{\"id\":" + to_string(hospitalId) + "}", req.version());
}
if (method == "POST" && target == "/api/departments")
{
    if (actorRole != "admin")
        return reply(http::status::forbidden, "{\"error\":\"Administrator access is required.\"}", req.version());
    string name = trimWhitespace(getField(req.body(), "name"));
    string hospital = getField(req.body(), "hospital_id");
    if (name.empty() || hospital.empty())
        return reply(http::status::bad_request, "{\"error\":\"Department name and hospital are required.\"}", req.version());
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(db, "INSERT OR IGNORE INTO departments(hospital_id,name) VALUES(?,?)", -1, &s, nullptr);
    sqlite3_bind_int(s, 1, stoi(hospital));
    sqlite3_bind_text(s, 2, name.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE)
        return reply(http::status::bad_request, "{\"error\":\"Could not create department.\"}", req.version());
    audit(actor, "department_created", name);
    return reply(http::status::created, "{\"status\":\"created\"}", req.version());
}
if (method == "POST" && target == "/api/doctors")
{
    if (actorRole != "admin")
        return reply(http::status::forbidden,
                     "{\"error\":\"Administrator access is required.\"}",
                     req.version());
    string name = getField(req.body(), "name"), email = getField(req.body(), "email"),
           pass = getField(req.body(), "password"), specialty = getField(req.body(), "specialty"),
           fee = getField(req.body(), "fee"), hospital = getField(req.body(), "hospital_id"),
           department = getField(req.body(), "department_id"), available = getField(req.body(), "available");
    if (name.empty() || email.empty() || pass.size() < 8 || specialty.empty() || hospital.empty())
        return reply(http::status::bad_request,
                     "{\"error\":\"Provide doctor name, email, password (8+ characters), hospital "
                     "and specialty.\"}",
                     req.version());
    string salt = randomSalt(), ph = hashPassword(pass, salt), t = now();
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(
        db,
        "INSERT INTO users(name,email,salt,password_hash,role,created_at) VALUES(?,?,?,?,?,?)",
        -1,
        &s,
        nullptr);
    sqlite3_bind_text(s, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, email.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 3, salt.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 4, ph.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 5, "doctor", -1, SQLITE_STATIC);
    sqlite3_bind_text(s, 6, t.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE)
        return reply(http::status::conflict,
                     "{\"error\":\"That email is already registered.\"}",
                     req.version());
    int uid = (int)sqlite3_last_insert_rowid(db);
    sqlite3_prepare_v2(
        db,
        "INSERT INTO doctors(user_id,hospital_id,specialty,fee,available,department_id) VALUES(?,?,?,?,?,?)",
        -1,
        &s,
        nullptr);
    sqlite3_bind_int(s, 1, uid);
    sqlite3_bind_int(s, 2, stoi(hospital));
    sqlite3_bind_text(s, 3, specialty.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, 4, fee.empty() ? 0 : stod(fee));
    sqlite3_bind_text(
        s, 5, available.empty() ? "Mon-Fri" : available.c_str(), -1, SQLITE_TRANSIENT);
    if (department.empty()) sqlite3_bind_null(s, 6); else sqlite3_bind_int(s, 6, stoi(department));
    rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE)
        return reply(http::status::bad_request,
                     "{\"error\":\"Could not create doctor profile; check the hospital ID.\"}",
                     req.version());
    int doctorId = (int)sqlite3_last_insert_rowid(db);
    audit(actor, "doctor_created", name);
    return reply(
        http::status::created, "{\"doctor_id\":" + to_string(doctorId) + "}", req.version());
}
if (method == "GET" && target == "/api/doctor/appointments")
{
    if (actorRole != "doctor")
        return reply(http::status::forbidden, "{\"error\":\"Doctor access is required.\"}", req.version());
    return reply(http::status::ok,
        queryJson("SELECT a.id,a.appointment_at,a.status,p.id AS patient_id,p.name AS patient FROM appointments a JOIN doctors d ON d.id=a.doctor_id JOIN users p ON p.id=a.patient_id WHERE d.user_id=" + to_string(actor) + " ORDER BY CASE WHEN a.status='booked' AND a.appointment_at >= datetime('now','localtime') THEN 0 ELSE 1 END,a.appointment_at ASC"), req.version());
}
if (method == "POST" && target == "/api/appointments")
{
    int patient = stoi(getField(req.body(), "patient_id"));
    int doctor = stoi(getField(req.body(), "doctor_id"));
    string at = getField(req.body(), "appointment_at");
    if (actorRole != "patient" || patient != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"You can only book appointments for your own patient account.\"}",
                     req.version());
    if (!isFutureAppointment(at))
        return reply(http::status::bad_request,
                     "{\"error\":\"Choose a valid future appointment date and time.\"}",
                     req.version());
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(
        db,
        "INSERT INTO appointments(patient_id,doctor_id,appointment_at,created_at) VALUES(?,?,?,?)",
        -1,
        &s,
        nullptr);
    sqlite3_bind_int(s, 1, patient);
    sqlite3_bind_int(s, 2, doctor);
    sqlite3_bind_text(s, 3, at.c_str(), -1, SQLITE_TRANSIENT);
    string t = now();
    sqlite3_bind_text(s, 4, t.c_str(), -1, SQLITE_TRANSIENT);
    int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE)
        return reply(http::status::conflict,
                     "{\"error\":\"That doctor already has a booking at this time, or the details "
                     "are invalid.\"}",
                     req.version());
    int id = (int)sqlite3_last_insert_rowid(db);
    audit(patient, "appointment_booked", "Appointment #" + to_string(id));
    notify(patient, "Your appointment has been booked.");
    sqlite3_stmt* doctorNotice = nullptr;
    sqlite3_prepare_v2(db, "SELECT user_id FROM doctors WHERE id=?", -1, &doctorNotice, nullptr);
    sqlite3_bind_int(doctorNotice, 1, doctor);
    if (sqlite3_step(doctorNotice) == SQLITE_ROW)
        notify(sqlite3_column_int(doctorNotice, 0), "A patient booked an appointment for " + at + ".");
    sqlite3_finalize(doctorNotice);
    return reply(http::status::created,
                 "{\"id\":" + to_string(id) + ",\"status\":\"booked\"}",
                 req.version());
}
if (method == "GET" && target.rfind("/api/appointments?patient_id=", 0) == 0)
{
    int p = stoi(target.substr(string("/api/appointments?patient_id=").size()));
    if (actorRole != "patient" || p != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"You can only view your own appointments.\"}",
                     req.version());
    return reply(
        http::status::ok,
        queryJson("SELECT a.id,a.appointment_at,a.status,u.name AS doctor,d.specialty,h.name AS "
                  "hospital FROM appointments a JOIN doctors d ON d.id=a.doctor_id JOIN users u ON "
                  "u.id=d.user_id JOIN hospitals h ON h.id=d.hospital_id WHERE a.patient_id=" +
                  to_string(p) + " ORDER BY CASE WHEN a.status='booked' AND "
                  "a.appointment_at >= datetime('now','localtime') THEN 0 ELSE 1 END, "
                  "CASE WHEN a.status='booked' THEN a.appointment_at END ASC, "
                  "a.appointment_at DESC"),
        req.version());
}
