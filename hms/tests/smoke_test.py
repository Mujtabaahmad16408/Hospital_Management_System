"""Basic smoke tests. Start the HMS server before running this script."""
import json
import os
import urllib.error
import urllib.request
import uuid

BASE = os.environ.get("HMS_BASE", "http://127.0.0.1:8080")

def call(path, method="GET", payload=None, token=None):
    data = None if payload is None else json.dumps(payload).encode()
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    req = urllib.request.Request(BASE + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req) as response:
            return response.status, json.loads(response.read().decode())
    except urllib.error.HTTPError as exc:
        return exc.code, json.loads(exc.read().decode())


def main():
    status, health = call("/api/health")
    assert status == 200 and health["status"] == "ok", health
    status, doctors = call("/api/doctors")
    assert status == 200 and len(doctors) >= 1, doctors

    # Patient-specific routes must reject unauthenticated requests.
    status, _ = call("/api/appointments?patient_id=1")
    assert status == 401, status

    email = f"smoke-{uuid.uuid4().hex[:10]}@example.local"
    status, user = call("/api/register", "POST", {
        "name": "Smoke Test Patient", "email": email,
        "password": "SmokeTest123!", "role": "patient"
    })
    assert status == 201 and user.get("token"), user
    token, patient_id = user["token"], user["id"]

    slot = f"2030-01-01 10:{int(uuid.uuid4().hex[:4], 16) % 60:02d}"
    payload = {"patient_id": patient_id, "doctor_id": int(doctors[0]["id"]), "appointment_at": slot}
    status, booking = call("/api/appointments", "POST", payload, token)
    assert status == 201, booking

    # The same doctor/time slot must not be double-booked.
    status, _ = call("/api/appointments", "POST", payload, token)
    assert status == 409, status

    # Cross-account record access must be blocked.
    status, _ = call("/api/records?patient_id=1", token=token)
    assert status == 403, status

    status, result = call("/api/appointments/manage", "POST", {
        "appointment_id": booking["id"], "action": "cancel"
    }, token)
    assert status == 200, result
    print("All HMS smoke tests passed.")


if __name__ == "__main__":
    main()
