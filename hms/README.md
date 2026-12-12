# CareBridge — Hospital Management System

Academic semester project: a browser-based hospital management system with a C++17 backend, SQLite database, and HTML/CSS/JavaScript frontend.

> **Demo safety notice:** This is educational software, not a clinical or production system. Use synthetic data only. It is not security-hardened for real patient information or internet deployment.

## Current features

- Patient self-registration and login; doctor and administrator demo accounts are seeded, and administrators can create additional doctor profiles.
- Passwords stored as salted PBKDF2-HMAC-SHA256 hashes; in-memory bearer sessions with logout.
- Hospital and doctor directory with specialty, city, consultation fees, availability and average ratings.
- Administrator workflows to add hospitals and doctor profiles.
- Appointment booking, cancellation and rescheduling. A SQLite partial unique index prevents two active bookings for the same doctor/time slot.
- Patient health notes, patient-controlled doctor consent (grant/revoke), and consent-checked doctor record access.
- In-app notifications and audit logging for important actions.
- Responsive browser interface with patient, doctor and administrator views.

## Requirements

- C++17 compiler (MSVC 2019+ or GCC/Clang)
- CMake 3.20+
- SQLite3 development package
- Boost 1.70+ headers (Boost.Asio/Beast)
- OpenSSL development package

On Windows, the included `vcpkg.json` lists the required libraries. Install vcpkg, then configure CMake with its toolchain file.

## Build and run (CMake)

```bash
cmake -S . -B build
cmake --build build --config Release
```

### Windows (Visual Studio)

Install Visual Studio's **Desktop development with C++** workload and CMake, then install vcpkg and the dependencies from `vcpkg.json`:

```powershell
vcpkg install
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=C:/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
.\build\Release\hms.exe
```

Run the executable from the project root so it can find `public/`. On Linux/macOS, run `./build/hms` from the project root after building. The C++ entry point is `src/main.cpp`; it includes the ordered backend implementation fragments in `src/main_part1.inc` through `src/main_part4.inc`.

Then open http://localhost:8080. To use another port, pass it as the first argument, e.g. `hms 8090`. The server binds to `127.0.0.1` only; it is not exposed to your local network.

The SQLite database `hospital.db` is created in the current working directory. The first run inserts synthetic hospitals and doctors. Demo doctor accounts use `DemoPass123!` with the email addresses `ayesha.demo@hms.local` and `hamza.demo@hms.local`. The seeded admin is `admin.demo@hms.local` with the same demo password. These credentials are for synthetic local testing only.

## API overview

- `GET /api/health`, `GET /api/hospitals`, `GET /api/doctors`
- `POST /api/register`, `POST /api/login`, `POST /api/logout`
- `POST /api/hospitals` and `POST /api/doctors` (administrator only)
- `POST /api/appointments`, `GET /api/appointments?patient_id=<id>`, `POST /api/appointments/manage`
- `POST /api/records`, `GET /api/records?patient_id=<id>`
- `GET /api/consents?patient_id=<id>`, `POST /api/consent`
- `POST /api/ratings`, `GET /api/notifications`, `GET /api/audit` (administrator only)

Protected endpoints require `Authorization: Bearer <token>`. JSON request bodies are used for POST endpoints. The frontend calls these endpoints directly.

## Tests

Start the server, then run:

```bash
python tests/smoke_test.py
```

Set `HMS_BASE` if the server is using a port other than 8080, for example `HMS_BASE=http://127.0.0.1:8090`.

## Known limitations and safety

This is an academic demonstration, not production healthcare software. Sessions are held in memory and expire when the server restarts. The server uses plain HTTP on loopback only; it does not provide TLS, password-reset flows, email delivery, rate limiting, persistent sessions, or production-grade operational monitoring. Input validation and error handling are intentionally scoped to a semester demo. Do not deploy it publicly or enter real patient data. Use only synthetic records.
