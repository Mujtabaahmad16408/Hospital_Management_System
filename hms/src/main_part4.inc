if (method == "POST" && target == "/api/appointments/manage")
{
    int id = stoi(getField(req.body(), "appointment_id"));
    string action = getField(req.body(), "action"), at = getField(req.body(), "appointment_at");
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(db, "SELECT patient_id,doctor_id FROM appointments WHERE id=?", -1, &s, nullptr);
    sqlite3_bind_int(s, 1, id);
    if (sqlite3_step(s) != SQLITE_ROW)
    {
        sqlite3_finalize(s);
        return reply(
            http::status::not_found, "{\"error\":\"Appointment not found.\"}", req.version());
    }
    int owner = sqlite3_column_int(s, 0);
    int doctorId = sqlite3_column_int(s, 1);
    sqlite3_finalize(s);
    if (actorRole != "patient" || owner != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"You can only manage your own appointments.\"}",
                     req.version());
    if (action == "cancel")
    {
        sqlite3_prepare_v2(
            db,
            "UPDATE appointments SET status='cancelled' WHERE id=? AND status='booked'",
            -1,
            &s,
            nullptr);
        sqlite3_bind_int(s, 1, id);
    }
    else if (action == "reschedule" && isFutureAppointment(at))
    {
        sqlite3_prepare_v2(
            db,
            "UPDATE appointments SET appointment_at=? WHERE id=? AND status='booked'",
            -1,
            &s,
            nullptr);
        sqlite3_bind_text(s, 1, at.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(s, 2, id);
    }
    else
        return reply(http::status::bad_request,
                     "{\"error\":\"Choose cancel or provide a valid reschedule date/time.\"}",
                     req.version());
    int rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE)
        return reply(
            http::status::conflict,
            "{\"error\":\"That slot is unavailable or the appointment is no longer active.\"}",
            req.version());
    audit(actor, "appointment_" + action, "Appointment #" + to_string(id));
    string patientMessage = action == "cancel" ? "Your appointment was cancelled." : "Your appointment was rescheduled.";
    notify(actor, patientMessage);
    sqlite3_stmt* doctorNotice = nullptr;
    sqlite3_prepare_v2(db, "SELECT user_id FROM doctors WHERE id=?", -1, &doctorNotice, nullptr);
    sqlite3_bind_int(doctorNotice, 1, doctorId);
    if (sqlite3_step(doctorNotice) == SQLITE_ROW)
        notify(sqlite3_column_int(doctorNotice, 0), action == "cancel" ? "A patient cancelled an appointment." : "A patient rescheduled an appointment.");
    sqlite3_finalize(doctorNotice);
    return reply(http::status::ok, "{\"status\":\"updated\"}", req.version());
}
if (method == "POST" && target == "/api/records")
{
    int p = stoi(getField(req.body(), "patient_id"));
    string title = trimWhitespace(getField(req.body(), "title"));
    string details = trimWhitespace(getField(req.body(), "details"));
    if (actorRole != "patient" || p != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"You can only add records to your own patient account.\"}",
                     req.version());
    if (title.empty() || details.empty())
        return reply(http::status::bad_request,
                     "{\"error\":\"Title and details are required.\"}",
                     req.version());
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(db,
                       "INSERT INTO records(patient_id,title,details,created_at) VALUES(?,?,?,?)",
                       -1,
                       &s,
                       nullptr);
    sqlite3_bind_int(s, 1, p);
    sqlite3_bind_text(s, 2, title.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 3, details.c_str(), -1, SQLITE_TRANSIENT);
    string t = now();
    sqlite3_bind_text(s, 4, t.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
    audit(p, "record_created", "Patient added a health record");
    return reply(http::status::created, "{\"status\":\"saved\"}", req.version());
}
if (method == "GET" && target.rfind("/api/records?patient_id=", 0) == 0)
{
    int p = stoi(target.substr(string("/api/records?patient_id=").size()));
    if (actorRole == "patient" && p == actor)
        return reply(http::status::ok,
                     queryJson("SELECT id,title,details,created_at FROM records WHERE patient_id=" +
                               to_string(p) + " ORDER BY created_at DESC"),
                     req.version());
    if (actorRole == "doctor")
    {
        sqlite3_stmt* cs = nullptr;
        sqlite3_prepare_v2(db,
                           "SELECT 1 FROM consents c JOIN doctors d ON d.id=c.doctor_id WHERE "
                           "c.patient_id=? AND d.user_id=? AND c.active=1",
                           -1,
                           &cs,
                           nullptr);
        sqlite3_bind_int(cs, 1, p);
        sqlite3_bind_int(cs, 2, actor);
        bool allowed = sqlite3_step(cs) == SQLITE_ROW;
        sqlite3_finalize(cs);
        if (allowed)
        {
            audit(actor,
                  "patient_records_viewed",
                  "Viewed patient #" + to_string(p) + " with active consent");
            return reply(
                http::status::ok,
                queryJson("SELECT id,title,details,created_at FROM records WHERE patient_id=" +
                          to_string(p) + " ORDER BY created_at DESC"),
                req.version());
        }
    }
    return reply(http::status::forbidden,
                 "{\"error\":\"Patient consent is required to view these records.\"}",
                 req.version());
}
if (method == "GET" && target.rfind("/api/consents?patient_id=", 0) == 0)
{
    int p = stoi(target.substr(string("/api/consents?patient_id=").size()));
    if (actorRole != "patient" || p != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"Only the patient can view their sharing permissions.\"}",
                     req.version());
    return reply(
        http::status::ok,
        queryJson("SELECT d.id AS doctor_id,u.name AS doctor,d.specialty,COALESCE(c.active,0) AS "
                  "active FROM doctors d JOIN users u ON u.id=d.user_id LEFT JOIN consents c ON "
                  "c.doctor_id=d.id AND c.patient_id=" +
                  to_string(p) + " ORDER BY u.name"),
        req.version());
}
if (method == "GET" && target.rfind("/api/consent-activity?patient_id=", 0) == 0)
{
    int p = stoi(target.substr(string("/api/consent-activity?patient_id=").size()));
    if (actorRole != "patient" || p != actor)
        return reply(http::status::forbidden, "{\"error\":\"Only the patient can view consent activity.\"}", req.version());
    return reply(http::status::ok,
        queryJson("SELECT id,details,created_at FROM audit_log WHERE actor_id=" + to_string(p) + " AND action='consent_updated' ORDER BY id DESC LIMIT 50"), req.version());
}
if (method == "POST" && target == "/api/consent")
{
    int p = stoi(getField(req.body(), "patient_id")), d = stoi(getField(req.body(), "doctor_id"));
    string active = getField(req.body(), "active");
    if (actorRole != "patient" || p != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"Only the patient can manage their sharing permissions.\"}",
                     req.version());
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(db,
                       "INSERT INTO consents(patient_id,doctor_id,active,updated_at) "
                       "VALUES(?,?,?,?) ON CONFLICT(patient_id,doctor_id) DO UPDATE SET "
                       "active=excluded.active,updated_at=excluded.updated_at",
                       -1,
                       &s,
                       nullptr);
    sqlite3_bind_int(s, 1, p);
    sqlite3_bind_int(s, 2, d);
    sqlite3_bind_int(s, 3, active == "true" || active == "1");
    string t = now();
    sqlite3_bind_text(s, 4, t.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
    sqlite3_stmt* doctorUser = nullptr;
    sqlite3_prepare_v2(db, "SELECT u.id,u.name FROM doctors d JOIN users u ON u.id=d.user_id WHERE d.id=?", -1, &doctorUser, nullptr);
    sqlite3_bind_int(doctorUser, 1, d);
    int doctorUserId = 0;
    string doctorName = "doctor";
    if (sqlite3_step(doctorUser) == SQLITE_ROW)
    {
        doctorUserId = sqlite3_column_int(doctorUser, 0);
        doctorName = (const char*)sqlite3_column_text(doctorUser, 1);
    }
    sqlite3_finalize(doctorUser);
    bool granted = active == "true" || active == "1";
    string consentMessage = granted ? "You granted " + doctorName + " access to your health records." : "You revoked " + doctorName + "'s access to your health records.";
    audit(p, "consent_updated", consentMessage);
    notify(p, consentMessage);
    if (doctorUserId) notify(doctorUserId, "A patient updated your health-record access permission. Status: " + string(granted ? "granted" : "revoked") + ".");
    return reply(http::status::ok, "{\"status\":\"updated\"}", req.version());
}
if (method == "GET" && target == "/api/notifications")
{
    // Create one in-app reminder per upcoming booked appointment within the next 24 hours.
    sqlite3_stmt* upcoming = nullptr;
    const char* reminderSql = actorRole == "doctor"
        ? "SELECT a.id,a.appointment_at FROM appointments a JOIN doctors d ON d.id=a.doctor_id WHERE d.user_id=? AND a.status='booked' AND a.appointment_at BETWEEN datetime('now','localtime') AND datetime('now','localtime','+24 hours')"
        : "SELECT id,appointment_at FROM appointments WHERE patient_id=? AND status='booked' AND appointment_at BETWEEN datetime('now','localtime') AND datetime('now','localtime','+24 hours')";
    sqlite3_prepare_v2(db, reminderSql, -1, &upcoming, nullptr);
    sqlite3_bind_int(upcoming, 1, actor);
    while (sqlite3_step(upcoming) == SQLITE_ROW)
    {
        int appointmentId = sqlite3_column_int(upcoming, 0);
        string appointmentAt = (const char*)sqlite3_column_text(upcoming, 1);
        string reminder = "Reminder: you have an appointment scheduled for " + appointmentAt + ".";
        sqlite3_stmt* exists = nullptr;
        sqlite3_prepare_v2(db, "SELECT 1 FROM notifications WHERE user_id=? AND message=? LIMIT 1", -1, &exists, nullptr);
        sqlite3_bind_int(exists, 1, actor);
        sqlite3_bind_text(exists, 2, reminder.c_str(), -1, SQLITE_TRANSIENT);
        bool already = sqlite3_step(exists) == SQLITE_ROW;
        sqlite3_finalize(exists);
        if (!already) notify(actor, reminder);
        (void)appointmentId;
    }
    sqlite3_finalize(upcoming);
    return reply(http::status::ok,
        queryJson("SELECT id,message,read_flag,created_at FROM notifications WHERE user_id=" + to_string(actor) + " ORDER BY created_at DESC"), req.version());
}
if (method == "GET" && target == "/api/audit")
{
    if (actorRole != "admin")
        return reply(http::status::forbidden,
                     "{\"error\":\"Administrator access is required.\"}",
                     req.version());
    return reply(http::status::ok,
                 queryJson("SELECT id,actor_id,action,details,created_at FROM audit_log ORDER BY "
                           "id DESC LIMIT 100"),
                 req.version());
}
if (method == "POST" && target == "/api/logout")
{
    sessions.erase(token);
    sessionRoles.erase(token);
    return reply(http::status::ok, "{\"status\":\"signed_out\"}", req.version());
}
if (method == "POST" && target == "/api/ratings")
{
    int p = stoi(getField(req.body(), "patient_id")), d = stoi(getField(req.body(), "doctor_id")),
        rating = stoi(getField(req.body(), "rating"));
    string comment = getField(req.body(), "comment");
    if (actorRole != "patient" || p != actor)
        return reply(http::status::forbidden,
                     "{\"error\":\"Only patients can submit ratings for their own account.\"}",
                     req.version());
    if (rating < 1 || rating > 5)
        return reply(http::status::bad_request,
                     "{\"error\":\"Rating must be between 1 and 5.\"}",
                     req.version());
    sqlite3_stmt* s = nullptr;
    sqlite3_prepare_v2(db,
                       "INSERT INTO ratings(patient_id,doctor_id,rating,comment) VALUES(?,?,?,?) "
                       "ON CONFLICT(patient_id,doctor_id) DO UPDATE SET "
                       "rating=excluded.rating,comment=excluded.comment",
                       -1,
                       &s,
                       nullptr);
    sqlite3_bind_int(s, 1, p);
    sqlite3_bind_int(s, 2, d);
    sqlite3_bind_int(s, 3, rating);
    sqlite3_bind_text(s, 4, comment.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
    audit(p, "doctor_rated", "Doctor rating submitted");
    return reply(http::status::ok, "{\"status\":\"saved\"}", req.version());
}
return reply(http::status::not_found, "{\"error\":\"Endpoint not found.\"}", req.version());
}
catch (const exception& e)
{
    return reply(
        http::status::bad_request, "{\"error\":\"" + jsonEscape(e.what()) + "\"}", req.version());
}
}
void session(tcp::socket socket)
{
    beast::flat_buffer buffer;
    beast::error_code ec;
    while (true)
    {
        http::request<http::string_body> req;
        http::read(socket, buffer, req, ec);
        if (ec == http::error::end_of_stream)
            break;
        if (ec)
            break;
        auto res = handle(req);
        bool close = res.need_eof();
        http::write(socket, res, ec);
        if (ec || close)
            break;
    }
    socket.shutdown(tcp::socket::shutdown_send, ec);
}
int main(int argc, char** argv)
{
    try
    {
        initDb();
        unsigned short port = 8080;
        if (argc > 1)
            port = (unsigned short)stoi(argv[1]);
        net::io_context ioc{1};
        tcp::acceptor acceptor{ioc, {net::ip::make_address("127.0.0.1"), port}};
        cout << "Hospital Management System API running at http://localhost:" << port << "\n";
        for (;;)
        {
            tcp::socket socket{ioc};
            acceptor.accept(socket);
            thread(session, move(socket)).detach();
        }
    }
    catch (const exception& e)
    {
        cerr << "Fatal: " << e.what() << "\n";
        return 1;
    }
}
